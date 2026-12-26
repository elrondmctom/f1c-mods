#include "snap_core.h"
#include <string.h>

/* ---- windows on the base section: a few per thread, so no locking ---- */
#define WIN (1u << 20)
#define NWIN 4u
typedef struct { uint8_t *v[NWIN]; uint32_t at[NWIN], turn; } View;
static View g_view[17];                                   /* 0 = the caller, others = helpers */
static uint8_t *win(const Snap *s, View *w, uint64_t off, uint32_t *room)
{
    uint32_t at = (uint32_t)(off / WIN), o = (uint32_t)(off % WIN), i; uint64_t total = (uint64_t)s->base16 << 4, from = (uint64_t)at * WIN;
    *room = WIN - o;
    for (i = 0; i < NWIN; ++i) if (w->v[i] && w->at[i] == at) return w->v[i] + o;
    i = w->turn++ % NWIN;
    if (w->v[i]) UnmapViewOfFile(w->v[i]);
    w->v[i] = MapViewOfFile(s->base, FILE_MAP_WRITE, (DWORD)(from >> 32), (DWORD)from, total - from < WIN ? (SIZE_T)(total - from) : WIN);
    w->at[i] = at;
    return w->v[i] ? w->v[i] + o : NULL;
}
static void win_close(void)
{
    unsigned t, i;
    for (t = 0; t < 17; ++t) for (i = 0; i < NWIN; ++i) if (g_view[t].v[i]) { UnmapViewOfFile(g_view[t].v[i]); g_view[t].v[i] = NULL; }
}
/* The copy of a block from byte o on: a pointer and how many bytes are in reach. NULL = no memory. */
static uint8_t *piece(const Snap *s, View *w, const SnBlk *b, uint32_t o, uint32_t *n)
{
    uint32_t room; uint8_t *p; uintptr_t sh = (uintptr_t)b->sh;
    *n = b->n - o;
    if (!(sh & 1)) return b->sh + o;
    p = win(s, w, ((uint64_t)(sh >> 1) << 4) + o, &room);
    if (*n > room) *n = room;
    return p;
}
static int differs(Snap *s, View *w, const SnBlk *b)
{
    uint32_t o, n; const uint8_t *p;
    for (o = 0; o < b->n; o += n) {
        if (!(p = piece(s, w, b, o, &n))) { s->failed = 1; return 1; }
        if (memcmp(b->a + o, p, n)) return 1;
    }
    return 0;
}

/* ---- the stage: copies of the pages written since the last snapshot ---- */
#define PAGES (1u << 20)
#define CHUNKS 2048u                                      /* of 256 pages */
#define KEEPCHUNKS 32u                                    /* kept in any case, up to 160 while memory is plentiful */
static uint32_t keep_chunks(void) { MEMORYSTATUSEX m = { .dwLength = sizeof m }; GlobalMemoryStatusEx(&m); return m.ullAvailVirtual > (600ull << 20) ? 160u : KEEPCHUNKS; }
static uint16_t g_use[PAGES];                             /* tracked blocks with bytes on this page; 0: the page may be gone */
static uint32_t g_slot[PAGES], g_bits[PAGES / 32], g_list[CHUNKS * 256u], g_copy[CHUNKS * 256u];   /* page of a slot; slots to fill at the snapshot */
static uint8_t *g_chunk[CHUNKS]; static uint32_t g_nchunk;
static int staged(uint32_t p) { return (g_bits[p >> 5] >> (p & 31)) & 1; }
static uint8_t *slot(uint32_t i) { return g_chunk[i >> 8] + ((i & 255u) << 12); }
static int stage_room(uint32_t pages)
{
    while (g_nchunk * 256u < pages) {
        if (g_nchunk == CHUNKS || !(g_chunk[g_nchunk] = VirtualAlloc(NULL, 1u << 20, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE))) return 0;
        ++g_nchunk;
    }
    return 1;
}
static void stage_shrink(uint32_t keep, uint32_t most) { while (g_nchunk > keep && most--) VirtualFree(g_chunk[--g_nchunk], 0, MEM_RELEASE); }
static void use_pages(const uint8_t *a, uint32_t n, int d)
{
    uint32_t p = (uint32_t)(uintptr_t)a >> 12, e = ((uint32_t)(uintptr_t)a + n - 1) >> 12;
    if (n) for (; p <= e; ++p) g_use[p] = (uint16_t)(g_use[p] + d);
}
/* A write that changes nothing: puts every page of the block on the next stage. */
static void touch(uint8_t *a, uint32_t n)
{
    uint8_t *e = a + n;
    for (; a < e; a = (uint8_t *)(((uintptr_t)a | 4095u) + 1)) { __asm__ volatile("lock orb $0, %0" : "+m"(*a)); if ((uintptr_t)a >= 0xFFFFF000u) break; }
}

/* ---- helpers ------------------------------------------------------------
 * The caller takes part, so a helper that never gets CPU time costs nothing
 * except the slice it already claimed. */
#define SLICE 2048u
static struct { Snap *s; void (*job)(View *w); volatile LONG next, left; HANDLE go, done; unsigned n; } g_par;
static int alive(const SnBlk *b, uint32_t q) { return b->a && b->birth <= q && b->death > q; }   /* SN_NONE is the largest number */
static int unwritten(const Snap *s, const SnBlk *b)
{
    uint32_t p = (uint32_t)(uintptr_t)b->a >> 12, e = ((uint32_t)(uintptr_t)b->a + (b->n ? b->n - 1 : 0)) >> 12;
    for (; p <= e; ++p) if (s->page[p] != 1) return 0;
    return 1;
}
static void job_verify(View *w)
{
    Snap *s = g_par.s;
    for (;;) {
        uint32_t i = (uint32_t)InterlockedExchangeAdd(&g_par.next, SLICE), e;
        if (i >= s->nblk) return;
        e = s->nblk - i < SLICE ? s->nblk : i + SLICE;
        for (; i < e; ++i) {
            const SnBlk *b = &s->blk[i];
            if (alive(b, s->next - 1) && b->death == SN_NONE && unwritten(s, b) && differs(s, w, b)) InterlockedIncrement(&s->missed);
        }
    }
}
static void job_stage(View *w)                            /* pages, then the static ranges in pieces */
{
    Snap *s = g_par.s; (void)w;
    for (;;) {
        uint32_t i = (uint32_t)InterlockedExchangeAdd(&g_par.next, 32), e, r, o;
        if (i < s->ncopy) {
            e = s->ncopy - i < 32 ? s->ncopy : i + 32;
            for (; i < e; ++i) memcpy(slot(g_copy[i]), (void *)(uintptr_t)(g_list[g_copy[i]] << 12), 4096);
            continue;
        }
        o = (i - ((s->ncopy + 31u) & ~31u)) << 12;       /* 32 steps = 128 KB */
        for (r = 0; r < s->nstat && o >= s->stat[r].n; ++r) o -= (s->stat[r].n + 0x1FFFFu) & ~0x1FFFFu;
        if (r == s->nstat) return;
        memcpy(s->stat_st[r] + o, s->stat[r].a + o, s->stat[r].n - o < 0x20000u ? s->stat[r].n - o : 0x20000u);
    }
}
static DWORD WINAPI par_thread(void *x)
{
    for (;;) {
        WaitForSingleObject(g_par.go, INFINITE);
        g_par.job(x);
        if (!InterlockedDecrement(&g_par.left)) SetEvent(g_par.done);
    }
    return 0;
}
void sn_threads(unsigned helpers)
{
    if (g_par.n || !helpers) return;
    g_par.go = CreateSemaphoreA(NULL, 0, 64, NULL);
    g_par.done = CreateEventA(NULL, FALSE, FALSE, NULL);
    if (!g_par.go || !g_par.done) return;
    while (g_par.n < helpers && g_par.n < 16) {
        HANDLE t = CreateThread(NULL, 65536, par_thread, &g_view[g_par.n + 1], STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
        if (!t) break;
        SetThreadPriority(t, THREAD_PRIORITY_ABOVE_NORMAL);
        CloseHandle(t); ++g_par.n;
    }
}
static void par_run(Snap *s, void (*job)(View *w))
{
    g_par.s = s; g_par.job = job; g_par.next = 0; g_par.left = (LONG)g_par.n;
    if (g_par.n) ReleaseSemaphore(g_par.go, (LONG)g_par.n, NULL);
    job(&g_view[0]);
    if (g_par.n) WaitForSingleObject(g_par.done, INFINITE);
}

static uint32_t hash_ptr(const void *p) { uint32_t x = (uint32_t)(uintptr_t)p >> 3; x *= 2654435761u; return x ^ (x >> 15); }

static int map_grow(Snap *s, uint32_t want)
{
    uint32_t nc = s->mapcap ? s->mapcap * 2 : 65536, i;
    uint32_t *m;
    while (nc / 2 < want) nc *= 2;
    m = HeapAlloc(s->heap, HEAP_ZERO_MEMORY, nc * sizeof *m);
    if (!m) return 0;
    s->mapused = 0;
    for (i = 0; i < s->nblk; ++i) if (s->blk[i].a) {
        uint32_t h = hash_ptr(s->blk[i].a) & (nc - 1);
        while (m[h]) h = (h + 1) & (nc - 1);
        m[h] = i + 1; ++s->mapused;
    }
    if (s->map) HeapFree(s->heap, 0, s->map);
    s->map = m; s->mapcap = nc;
    return 1;
}
static uint32_t map_find(const Snap *s, const void *p)
{
    uint32_t h;
    if (!s->mapcap) return SN_NONE;
    for (h = hash_ptr(p) & (s->mapcap - 1); s->map[h]; h = (h + 1) & (s->mapcap - 1))
        if (s->blk[s->map[h] - 1].a == p) return h;
    return SN_NONE;
}
static void map_del(Snap *s, const void *p)
{
    uint32_t m = s->mapcap - 1, h = map_find(s, p), j;
    if (h == SN_NONE) return;
    s->map[h] = 0; --s->mapused;
    for (j = (h + 1) & m; s->map[j]; j = (j + 1) & m) {     /* backward shift */
        uint32_t want = hash_ptr(s->blk[s->map[j] - 1].a) & m;
        if (((j - want) & m) >= ((j - h) & m)) { s->map[h] = s->map[j]; s->map[j] = 0; h = j; }
    }
}
static void blk_drop(Snap *s, uint32_t i, int real)
{
    SnBlk *b = &s->blk[i];
    void *p = b->a;
    map_del(s, p); use_pages(b->a, b->n, -1);
    if (b->sh) { if (!((uintptr_t)b->sh & 1)) HeapFree(s->heap, 0, b->sh); s->shadow_bytes -= b->n; }
    memset(b, 0, sizeof *b);
    b->next = s->freelist; s->freelist = i;
    if (real) s->real_free(p);
}

int sn_arm(Snap *s, uint32_t keep, uint64_t undo_limit, SnFreeFn real_free)
{
    unsigned i;
    s->heap = HeapCreate(0, 0, 0);
    if (!s->heap) return 0;
    s->blk = NULL; s->nblk = s->cap = 0; s->freelist = SN_NONE;
    s->map = NULL; s->mapcap = s->mapused = 0;
    memset(s->snap, 0, sizeof s->snap);
    s->oldest = s->next = 1;
    s->keep = keep < 2 ? 2 : keep > SN_MAX - 1 ? SN_MAX - 1 : keep;
    s->undo_bytes = s->shadow_bytes = 0; s->undo_limit = undo_limit;
    s->real_free = real_free; s->failed = 0;
    s->pending = s->live = s->pre = 0; s->staged = s->ncopy = s->untracked = 0; memset(g_use, 0, sizeof g_use); memset(g_bits, 0, sizeof g_bits);
    s->held = NULL; s->nheld = s->heldcap = s->heldpos = 0;
    for (i = 0; i < s->nstat; ++i)
        if (!(s->stat_sh[i] = HeapAlloc(s->heap, 0, s->stat[i].n)) || !(s->stat_st[i] = HeapAlloc(s->heap, 0, s->stat[i].n))) { HeapDestroy(s->heap); s->heap = NULL; return 0; }
    s->base = NULL; s->base16 = 0; s->uview = NULL;
    s->armed = 1;
    return 1;
}

int sn_add_block(Snap *s, void *p, uint32_t n)
{
    uint32_t i, h;
    if (!p) return 1;
    if ((s->mapused + 1) * 2 > s->mapcap && !map_grow(s, s->mapused + 1)) goto fail;
    if (map_find(s, p) != SN_NONE) return 1;
    if (s->freelist != SN_NONE) { i = s->freelist; s->freelist = s->blk[i].next; }
    else {
        if (s->nblk == s->cap) {
            uint32_t nc = s->cap ? s->cap + s->cap / 2 : 32768;
            SnBlk *nb = s->blk ? HeapReAlloc(s->heap, 0, s->blk, nc * sizeof *nb) : HeapAlloc(s->heap, 0, nc * sizeof *nb);
            if (!nb) goto fail;
            s->blk = nb; s->cap = nc;
        }
        i = s->nblk++;
    }
    s->blk[i] = (SnBlk){ p, n, s->next, SN_NONE, NULL, 0 };
    use_pages(p, n, 1);
    if (s->next != s->oldest) touch(p, n);               /* its bytes at the next snapshot must be on the stage, written or not */
    for (h = hash_ptr(p) & (s->mapcap - 1); s->map[h]; h = (h + 1) & (s->mapcap - 1)) {}
    s->map[h] = i + 1; ++s->mapused;
    return 1;
fail:
    s->failed = 1;
    return 0;
}

int sn_reserve(Snap *s, uint32_t extra)
{
    uint32_t want = s->nblk + extra; void *m;
    if (want > s->cap) {
        if (!(m = s->blk ? HeapReAlloc(s->heap, 0, s->blk, want * sizeof *s->blk) : HeapAlloc(s->heap, 0, want * sizeof *s->blk))) return 0;
        s->blk = m; s->cap = want;
    }
    if (extra > s->heldcap) {
        if (!(m = s->held ? HeapReAlloc(s->heap, 0, s->held, extra * 4) : HeapAlloc(s->heap, 0, extra * 4))) return 0;
        s->held = m; s->heldcap = extra;
    }
    return s->mapcap / 2 >= want || map_grow(s, want);
}

int sn_free_block(Snap *s, void *p)
{
    uint32_t h = map_find(s, p), i;
    if (h == SN_NONE) return 0;
    i = s->map[h] - 1;
    if (s->blk[i].death != SN_NONE) return 1;               /* double free: ignore */
    if (s->blk[i].birth == s->next) blk_drop(s, i, 1);      /* in no snapshot */
    else {
        if (s->nheld == s->heldcap) {
            uint32_t nc = s->heldcap ? s->heldcap * 2 : 16384;
            uint32_t *nh = s->held ? HeapReAlloc(s->heap, 0, s->held, nc * 4) : HeapAlloc(s->heap, 0, nc * 4);
            if (!nh) { s->failed = 1; return 1; }        /* leak it; capture stops */
            s->held = nh; s->heldcap = nc;
        }
        s->held[s->nheld++] = i;
        s->blk[i].death = s->next;
    }
    return 1;
}

/* Undo record: tag (static range, or 16 + block index), offset, length, bytes.
 * A block index stays valid as long as any record can name it: the block was
 * alive in the next newer snapshot, so it cannot have been dropped yet. */
#define UNDO_HEAD 12u
static int undo_put(Snap *s, SnSnap *u, uint32_t tag, uint32_t off, const uint8_t *old, uint32_t n)
{
    uint32_t need = UNDO_HEAD + ((n + 3) & ~3u), head[3] = { tag, off, n };
    uint8_t *at;
    if (!s->uview || u->fill[u->nparts - 1] + need > SN_UCHUNK) {
        HANDLE h;
        if (s->uview) { UnmapViewOfFile(s->uview); s->uview = NULL; }
        if (u->nparts == SN_UMAX || !(h = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, SN_UCHUNK, NULL))) { s->failed = 1; return 0; }
        u->part[u->nparts] = h; u->fill[u->nparts++] = 0; s->undo_bytes += SN_UCHUNK;
        if (!(s->uview = MapViewOfFile(h, FILE_MAP_WRITE, 0, 0, 0))) { s->failed = 1; return 0; }
    }
    at = s->uview + u->fill[u->nparts - 1];
    memcpy(at, head, UNDO_HEAD);
    memcpy(at + UNDO_HEAD, old, n);
    u->fill[u->nparts - 1] += need;
    return 1;
}
/* Record where live differs from the shadow, then bring the shadow up to date. */
static int diff_region(Snap *s, SnSnap *u, uint32_t tag, uint32_t at, const uint8_t *live, uint8_t *sh, uint32_t n) /* at: place of this piece in its block */
{
    uint32_t big, o, e;
    for (big = 0; big < n; big += 4096) {
        uint32_t bl = n - big < 4096 ? n - big : 4096;
        if (!memcmp(live + big, sh + big, bl)) continue;
        for (o = big; o < big + bl; o += SN_CHUNK) {
            e = big + bl - o < SN_CHUNK ? big + bl - o : SN_CHUNK;
            if (!memcmp(live + o, sh + o, e)) continue;
            if (u && !undo_put(s, u, tag, at + o, sh + o, e)) return 0;
            memcpy(sh + o, live + o, e);
            s->changed_bytes += e;
        }
    }
    return 1;
}
static void copy_back(uint8_t *live, const uint8_t *sh, uint32_t n)
{
    uint32_t o, l;
    for (o = 0; o < n; o += SN_CHUNK) {
        l = n - o < SN_CHUNK ? n - o : SN_CHUNK;
        if (memcmp(live + o, sh + o, l)) memcpy(live + o, sh + o, l);
    }
}
static void snap_clear(Snap *s, SnSnap *q)
{
    while (q->nparts) { CloseHandle(q->part[--q->nparts]); s->undo_bytes -= SN_UCHUNK; }
    memset(q, 0, sizeof *q);
}
static void drop_oldest(Snap *s)
{
    snap_clear(s, sn_get(s, s->oldest++));                /* its blocks go in sn_trim */
}
void sn_trim(Snap *s, uint32_t n)
{
    if (!s->armed) return;
    while (n-- && s->heldpos < s->nheld && s->blk[s->held[s->heldpos]].death <= s->oldest) blk_drop(s, s->held[s->heldpos++], 1);
    if (s->heldpos > 32768 && s->heldpos * 2 > s->nheld) {
        s->nheld -= s->heldpos;
        memmove(s->held, s->held + s->heldpos, s->nheld * 4);
        s->heldpos = 0;
    }
}

uint32_t sn_verify(Snap *s)
{
    s->missed = 0;
    if (!sn_work(s, -1) || s->failed) return 1;
    if (s->page && s->next != s->oldest) par_run(s, job_verify);
    return (uint32_t)s->missed;
}

static double ms_now(void)
{
    static double per; LARGE_INTEGER t;
    if (per == 0) { QueryPerformanceFrequency(&t); per = 1000.0 / (double)t.QuadPart; }
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart * per;
}
/* The stage holds snapshot q = next - 1 and the shadow q - 1. Blocks are taken as they
 * were at q: whatever the game freed or allocated since shows in death and birth. */
int sn_work(Snap *s, double ms)
{
    double end = ms < 0 ? 1e300 : ms_now() + ms; uint32_t q = s->next - 1, i, o, n, e, pg, work = 0; SnSnap *prev;
    if (!s->armed || !s->pending) return 1;
    if (s->failed) return 0;
    prev = sn_get(s, q - 1);
    for (; s->dg_stat < s->nstat; ++s->dg_stat, s->dg_off = 0) {
        i = s->dg_stat;
        for (; s->dg_off < s->stat[i].n; s->dg_off += n) {
            if (ms_now() > end) return 0;
            n = s->stat[i].n - s->dg_off < 65536 ? s->stat[i].n - s->dg_off : 65536;
            if (!diff_region(s, prev, i, s->dg_off, s->stat_st[i] + s->dg_off, s->stat_sh[i] + s->dg_off, n)) return 0;
        }
    }
    for (; s->dg_blk < s->dg_n; ++s->dg_blk, s->dg_off = 0) {
        SnBlk *b = &s->blk[i = s->dg_blk];
        if (!(i & 1023u) && !s->dg_off && ms_now() > end) return 0;
        if (!alive(b, q)) continue;
        if (b->birth == q && !b->sh) {
            if (!(b->sh = HeapAlloc(s->heap, 0, b->n ? b->n : 1))) { s->failed = 1; return 0; }
            s->shadow_bytes += b->n;
        }
        for (; s->dg_off < b->n; s->dg_off = e) {
            const uint8_t *from; uint8_t *to;
            pg = (uint32_t)(uintptr_t)(b->a + s->dg_off) >> 12; e = 4096u - ((uint32_t)(uintptr_t)(b->a + s->dg_off) & 4095u);
            e = b->n - s->dg_off < e ? b->n : s->dg_off + e;
            if (!staged(pg)) { if (b->birth == q) { s->failed = 2; return 0; } continue; }
            if (++work >= 16) { work = 0; if (ms_now() > end) return 0; }
            from = s->live ? b->a + s->dg_off : slot(g_slot[pg]) + ((uintptr_t)(b->a + s->dg_off) & 4095u);
            for (o = s->dg_off; o < e; o += n, from += n) {
                if (!(to = piece(s, &g_view[0], b, o, &n))) { s->failed = 1; return 0; }
                if (n > e - o) n = e - o;
                if (b->birth == q) memcpy(to, from, n);
                else if (!diff_region(s, prev, 16u + i, o, from, to, n)) return 0;
            }
        }
    }
    if (s->uview) { UnmapViewOfFile(s->uview); s->uview = NULL; }
    if (g_nchunk > KEEPCHUNKS && ms >= 0) { n = keep_chunks(); stage_shrink(n, 2); if (g_nchunk > n) return 0; }
    s->pending = s->live = 0;
    while (s->undo_bytes > s->undo_limit && s->next - s->oldest > 2) drop_oldest(s);
    return 1;
}

static int first_copy(Snap *s)                            /* everything, outside the address space, while the game waits */
{
    uint64_t total = 0; uint32_t i, o, n; uint8_t *p;
    for (i = 0; i < s->nstat; ++i) memcpy(s->stat_sh[i], s->stat[i].a, s->stat[i].n);
    for (i = 0; i < s->nblk; ++i) if (s->blk[i].a) total += (s->blk[i].n + 15u) >> 4;
    if (total >= 0x7FFFFFFFu) return 0;
    s->base16 = (uint32_t)total;
    if (total && !(s->base = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, (DWORD)(total >> 28), (DWORD)(total << 4), NULL))) return 0;
    for (total = 0, i = 0; i < s->nblk; ++i) {
        SnBlk *b = &s->blk[i];
        if (!b->a) continue;
        b->sh = (uint8_t *)(uintptr_t)((uint32_t)total * 2u + 1u); total += (b->n + 15u) >> 4; s->shadow_bytes += b->n;
        for (o = 0; o < b->n; o += n) {
            if (!(p = piece(s, &g_view[0], b, o, &n))) return 0;
            memcpy(p, b->a + o, n);
        }
    }
    if (s->page && stage_room(KEEPCHUNKS * 256u)) for (i = 0; i < KEEPCHUNKS; ++i) memset(g_chunk[i], 1, 1u << 20);   /* ready for use */
    return 1;
}
int sn_pre(Snap *s)
{
    uint32_t i, j;
    if (!s->armed || s->failed || s->pending || s->pre || !s->page || s->next == s->oldest) return 0;
    memset(g_bits, 0, sizeof g_bits); s->staged = 0; s->pre_at = 0;
    for (i = 0; i < PAGES; i += 8) {
        uint64_t w; memcpy(&w, s->page + i, 8);
        if (!(w & 0x0202020202020202ull)) continue;
        for (j = i; j < i + 8; ++j) if (s->page[j] == 2 && g_use[j] && s->staged < CHUNKS * 256u) {
            g_bits[j >> 5] |= 1u << (j & 31); g_slot[j] = s->staged; g_list[s->staged++] = j;
        }
    }
    return s->pre = 1;
}
void sn_pre_work(Snap *s, double ms)
{
    double end = ms_now() + ms; uint32_t i;
    if (!s->pre) return;
    while (s->pre_at < s->staged) {
        i = s->pre_at;
        if (!(i & 15u) && ms_now() > end) return;
        if (!stage_room(i + 1)) return;
        if (g_use[g_list[i]]) memcpy(slot(i), (void *)(uintptr_t)(g_list[i] << 12), 4096);   /* else the page may be gone */
        s->pre_at = i + 1;
    }
}
void sn_pre_done(Snap *s, uint8_t *page)
{
    uint32_t i; uint64_t w;
    if (s->pre) for (i = 0; i < PAGES; i += 8) { memcpy(&w, page + i, 8); if (w & 0x0202020202020202ull) { w ^= (w & 0x0202020202020202ull) | ((w & 0x0202020202020202ull) >> 1); memcpy(page + i, &w, 8); } }   /* 2 -> 1 */
}
int sn_capture(Snap *s, double clock, const uint32_t user[4])
{
    uint32_t q = s->next, i, j;
    int first = s->oldest == s->next;
    SnSnap *cur;
    if (!s->armed || !sn_work(s, -1) || s->failed) return 0;
    s->changed_bytes = 0;
    s->dead_blocks = s->nheld - s->heldpos; s->live_blocks = s->mapused - s->dead_blocks;
    if (first) { if (!first_copy(s)) { s->failed = 1; return 0; } }
    else {
        uint32_t early = s->pre ? s->pre_at : 0;             /* slots below this hold their page as it was some time after sn_pre */
        if (!s->pre) { memset(g_bits, 0, sizeof g_bits); s->staged = 0; }
        s->live = !s->page; s->untracked = s->ncopy = 0;
        for (i = early; i < s->staged; ++i) if (g_use[g_list[i]]) g_copy[s->ncopy++] = i;
        for (i = 0; i < PAGES; i += 8) {
            uint64_t u[2], w = 0; memcpy(u, g_use + i, 16);
            if (!(u[0] | u[1])) continue;
            if (s->page) { memcpy(&w, s->page + i, 8); if (w == 0x0101010101010101ull) continue; }
            for (j = i; j < i + 8; ++j) if (g_use[j] && (!s->page || s->page[j] != 1)) {
                if (s->page && !s->page[j]) ++s->untracked;
                if (staged(j)) { if (g_slot[j] < early) g_copy[s->ncopy++] = g_slot[j]; continue; }   /* written again since */
                g_bits[j >> 5] |= 1u << (j & 31);
                if (s->staged < CHUNKS * 256u) { g_slot[j] = s->staged; g_list[s->staged] = j; g_copy[s->ncopy++] = s->staged++; } else s->live = 1;
            }
        }
        if (!s->live && !stage_room(s->staged)) { s->live = 1; stage_shrink(KEEPCHUNKS, CHUNKS); }
        if (s->live) s->ncopy = 0;                           /* the statics are copied all the same */
        s->pre = 0;
        par_run(s, job_stage);
    }
    cur = sn_get(s, q);
    memset(cur, 0, sizeof *cur);
    cur->used = 1; cur->clock = clock; memcpy(cur->user, user, sizeof cur->user);
    s->next = q + 1;
    if (!first) { s->pending = 1; s->dg_stat = s->dg_blk = s->dg_off = 0; s->dg_n = s->nblk; }
    if (s->live && !sn_work(s, -1)) return 0;                /* cannot wait: the game is about to go on writing */
    while (s->next - s->oldest > s->keep) drop_oldest(s);
    return 1;
}

static void mark_pins(Snap *s, uint8_t *pinned)
{
    unsigned r; uint32_t o;
    memset(pinned, 0, s->nblk);
    for (r = 0; r < s->npin; ++r)
        for (o = 0; o + 4 <= s->pin[r].n; o += 4) {
            void *p; uint32_t h;
            memcpy(&p, s->pin[r].a + o, 4);
            if (p && (h = map_find(s, p)) != SN_NONE) pinned[s->map[h] - 1] = 1;
        }
}

int sn_restore(Snap *s, uint32_t k)
{
    uint32_t q, i, o, n;
    uint8_t *pinned;
    if (!s->armed || s->failed || k < s->oldest || k >= s->next) return 0;
    if (!sn_work(s, -1)) return 0;
    s->pre = 0;
    if (!(pinned = HeapAlloc(s->heap, 0, s->nblk + 1))) return 0;
    mark_pins(s, pinned);
    /* 1. Walk the shadow back: undo record q turns state q+1 into state q. */
    for (q = s->next - 1; q-- > k;) {
        const SnSnap *u = sn_get(s, q);
        for (i = 0; i < u->nparts; ++i) {
            uint8_t *v = MapViewOfFile(u->part[i], FILE_MAP_READ, 0, 0, 0);
            if (!v) { s->failed = 1; HeapFree(s->heap, 0, pinned); return 0; }   /* the game's memory is untouched so far */
            for (o = 0; o < u->fill[i];) {
                uint32_t head[3], d, n; const uint8_t *from = v + o + UNDO_HEAD;
                memcpy(head, v + o, UNDO_HEAD);
                if (head[0] < 16u) memcpy(s->stat_sh[head[0]] + head[1], from, head[2]);
                else for (d = 0; d < head[2]; d += n) {
                    uint8_t *p = piece(s, &g_view[0], &s->blk[head[0] - 16u], head[1] + d, &n);
                    if (!p) { s->failed = 1; UnmapViewOfFile(v); HeapFree(s->heap, 0, pinned); return 0; }
                    if (n > head[2] - d) n = head[2] - d;
                    memcpy(p, from + d, n);
                }
                o += UNDO_HEAD + ((head[2] + 3) & ~3u);
            }
            UnmapViewOfFile(v);
        }
    }
    /* 2. Heap: revive, restore, or release each block. */
    for (i = 0; i < s->nblk; ++i) {
        SnBlk *b = &s->blk[i];
        if (!b->a) continue;
        if (b->birth > k) {                       /* did not exist yet */
            if (pinned[i] && b->death == SN_NONE) b->birth = k + 1;
            else { blk_drop(s, i, 1); pinned[i] = 0; }
            continue;
        }
        if (b->death <= k) { pinned[i] = 0; continue; } /* already freed at k; an older snapshot holds it */
        b->death = SN_NONE;
        if (!pinned[i]) for (o = 0; o < b->n; o += n) {
            uint8_t *p; int tries = 0;
            while (!(p = piece(s, &g_view[0], b, o, &n)) && ++tries < 50) Sleep(2);   /* half-way: do not give up lightly */
            if (!p) { s->failed = 1; HeapFree(s->heap, 0, pinned); return 0; }
            copy_back(b->a + o, p, n);
        }
    }
    for (i = s->heldpos, o = 0; i < s->nheld; ++i) {  /* o: write index */
        const SnBlk *b = &s->blk[s->held[i]];
        if (b->a && b->death != SN_NONE) s->held[o++] = s->held[i];
    }
    s->nheld = o; s->heldpos = 0;
    /* 3. Statics, then forget everything newer than k. */
    for (i = 0; i < s->nstat; ++i) copy_back(s->stat[i].a, s->stat_sh[i], s->stat[i].n);
    for (q = k + 1; q < s->next; ++q) snap_clear(s, sn_get(s, q));
    {
        SnSnap *u = sn_get(s, k);                            /* keep its clock, drop its undo record */
        while (u->nparts) { CloseHandle(u->part[--u->nparts]); s->undo_bytes -= SN_UCHUNK; }
    }
    s->next = k + 1;
    if (s->after_restore) s->after_restore();
    for (i = 0; i < s->nblk; ++i) if (pinned[i]) touch(s->blk[i].a, s->blk[i].n);   /* these differ from the shadow without a write */
    HeapFree(s->heap, 0, pinned);
    return 1;
}

void sn_disarm(Snap *s)
{
    uint32_t i;
    if (!s->armed) return;
    s->armed = 0;
    for (i = 0; i < s->nblk; ++i)
        if (s->blk[i].a && s->blk[i].death != SN_NONE) s->real_free(s->blk[i].a);
    for (i = 0; i < SN_MAX; ++i) snap_clear(s, &s->snap[i]);
    if (s->uview) { UnmapViewOfFile(s->uview); s->uview = NULL; }
    win_close(); stage_shrink(0, CHUNKS); s->pending = s->pre = 0;
    if (s->base) { CloseHandle(s->base); s->base = NULL; }
    HeapDestroy(s->heap);
    s->heap = NULL; s->blk = NULL; s->map = NULL; s->held = NULL;
    s->nheld = s->heldcap = s->heldpos = 0;
    s->nblk = s->cap = s->mapcap = s->mapused = 0;
    s->undo_bytes = s->shadow_bytes = 0;
}
