/* A fake rFactor (addresses as seen in the running program) whose whole state lives in its own heap and static data, so that every frame has a known checksum.
 * Rewinds must bring back exactly the state of an earlier frame, and the game must then play on identically.
 * Direct3D objects count references and must neither die early nor leak; the replay file must stay in order.
 * usage: test_rewind.exe <test dll> <blocks> <game seconds> <seed> [real program, for the fixed places] */
#include <windows.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../find_code.h"
#define TCALL __attribute__((thiscall))
#define G(t, va) (*(t volatile *)(img + (va) - 0x400000))
#define P(va) ((void *)(img + (va) - 0x400000))
#define V(va) ((uint32_t)(uintptr_t)P(va))
typedef TCALL uintptr_t (*M0)(void *);
#define CALL(o, off) (((M0)(*(void ***)(o))[(off) / 4])(o))
static uint8_t *img; static HANDLE heap; static volatile LONG quit;
static unsigned bad; static const char *first_bad;
#define CHECK(c, what) do { if (!(c)) { if (!first_bad) first_bad = what; ++bad; } } while (0)
static void *(__cdecl *gcall)(void *fn, int n, ...);            /* calls fn from an address inside the game */
#define SLOTFN(va) ((void *)(uintptr_t)G(uint32_t, va))
#define gAlloc(n)      gcall(SLOTFN(0x6A20D0), 3, heap, 0, n)
#define gReAlloc(p, n) gcall(SLOTFN(0x6A2178), 4, heap, 0, p, n)
#define gFree(p)       gcall(SLOTFN(0x6A2108), 3, heap, 0, p)

/* ---- game state: statics at 0x9A0000 ---- */
#define FRAME G(uint32_t, 0x9A0000)
#define RNG   G(uint32_t, 0x9A0004)
#define TAB   G(uint8_t **, 0x9A0008)
#define NBLK  G(uint32_t, 0x9A000C)
#define DEVST G(uint32_t, 0x9A0010)            /* what the game believes the device state is */
#define OBJ   G(void **, 0x9A0014)
#define OBJID G(uint32_t *, 0x9A0018)
#define SUM   G(uint64_t, 0x9A0020)            /* running checksum of all block contents */
#define STRM  G(void *, 0x9A0028)
#define MTX   G(HANDLE, 0x9A0030)
#define SOBJ  G(uint8_t *, 0x9A0034)           /* a stream object of the game */
#define FILE5 (&G(uint32_t, 0x86B980 + 32 * 5)) /* pointer, left, buffer, flags, number */
#define CLK   G(double, 0x77A9A4)
#define NOBJ 64
static uint32_t rnd(void) { uint32_t x = RNG; x ^= x << 13; x ^= x >> 17; x ^= x << 5; return RNG = x; }
typedef struct { uint32_t n, seed; } Head;
static uint64_t mix(uint32_t i, Head h) { uint64_t x = ((uint64_t)h.n << 32 | h.seed) + i * 0x9E3779B97F4A7C15ull; x ^= x >> 31; x *= 0xBF58476D1CE4E5B9ull; return x ^ x >> 29; }
static void fill(uint32_t i, uint8_t *p, uint32_t n, uint32_t seed) { Head h = { n, seed }; memcpy(p, &h, 8); for (uint32_t k = 8; k < n; k++) p[k] = (uint8_t)(seed + k * 7); TAB[i] = p; SUM += mix(i, h); }
static Head head(uint32_t i) { Head h; memcpy(&h, TAB[i], 8); return h; }
static int good(uint32_t i, uint32_t upto) { const uint8_t *p = TAB[i]; Head h = head(i); if (upto > h.n) upto = h.n; for (uint32_t k = 8; k < upto; k++) if (p[k] != (uint8_t)(h.seed + k * 7)) return 0; return 1; }
static uint64_t full_sum(void) { uint64_t s = 0; for (uint32_t i = 0; i < NBLK; i++) { CHECK(good(i, ~0u), "block content"); s += mix(i, head(i)); } return s; }

/* ---- Direct3D: real reference counts live here, outside the game ---- */
typedef struct { void **vt; int refs; uint32_t id; int kind; uint32_t st; } Obj;
static int g_live, g_blocks_live; static uint32_t g_ids = 1, dev_state; static void *vt_obj[4][20], *vt_dev[119]; static void **dev_vt = vt_dev; static Obj backbuf;
static ULONG WINAPI o_addref(Obj *o) { CHECK(o->refs > 0, "addref of a dead object"); return (ULONG)++o->refs; }
static ULONG WINAPI o_release(Obj *o) { CHECK(o->refs > 0, "release of a dead object"); if (o->refs > 0 && !--o->refs) { --g_live; if (o->kind == 2) --g_blocks_live; } return (ULONG)o->refs; }
static LONG newobj(int kind, void **pp) { Obj *o = calloc(1, sizeof *o); o->vt = vt_obj[kind]; o->refs = 1; o->kind = kind; o->id = g_ids++; ++g_live; *pp = o; return 0; }   /* memory is kept: dead objects stay checkable */
static LONG WINAPI o_level(Obj *o, uint32_t l, void **pp) { (void)o; (void)l; return newobj(3, pp); }
static LONG WINAPI b_capture(Obj *o) { o->st = dev_state; return 0; }
static LONG WINAPI b_apply(Obj *o) { dev_state = o->st; return 0; }
static LONG WINAPI s_desc(Obj *o, uint32_t *d) { (void)o; d[6] = 1920; d[7] = 1080; return 0; }
static unsigned g_fills, g_presents;
static LONG WINAPI v_tex(void *d, uint32_t a, uint32_t b, uint32_t c, uint32_t e, uint32_t f, uint32_t p, void **pp, void *h) { (void)d;(void)a;(void)b;(void)c;(void)e;(void)f;(void)p;(void)h; return newobj(0, pp); }
static LONG WINAPI v_vb(void *d, uint32_t a, uint32_t b, uint32_t c, uint32_t p, void **pp, void *h) { (void)d;(void)a;(void)b;(void)c;(void)p;(void)h; return newobj(1, pp); }
static LONG WINAPI v_block(void *d, uint32_t t, void **pp) { (void)d;(void)t; newobj(2, pp); ((Obj *)*pp)->st = dev_state; ++g_blocks_live; return 0; }
static LONG WINAPI v_back(void *d, uint32_t a, uint32_t b, uint32_t c, void **pp) { (void)d;(void)a;(void)b;(void)c; o_addref(&backbuf); *pp = &backbuf; return 0; }
static LONG WINAPI v_present(void *d, uint32_t a, uint32_t b, uint32_t c, uint32_t e) { (void)d;(void)a;(void)b;(void)c;(void)e; ++g_presents; return 0; }
static LONG WINAPI v_fill(void *d, void *s, const RECT *r, uint32_t c) { (void)d;(void)s;(void)c; CHECK(r->left >= 0 && r->right <= 1920 && r->right > r->left && r->bottom > r->top && r->bottom <= 1080, "message off screen"); ++g_fills; return 0; }
static LONG WINAPI v_reset(void *d, void *pp) { (void)d;(void)pp; CHECK(!g_blocks_live, "state blocks alive at reset"); return 0; }
static LONG WINAPI v_qi(void *d, const void *iid, void **pp) { (void)iid; *pp = d; return 0; }
static ULONG WINAPI v_ref(void *d) { (void)d; return 1; }
#define NOFN(n) static LONG WINAPI v_no##n
NOFN(2)(int a, int b) { (void)a;(void)b; return -1; } NOFN(3)(int a, int b, int c) { (void)a;(void)b;(void)c; return -1; }
NOFN(5)(int a, int b, int c, int d, int e) { (void)a;(void)b;(void)c;(void)d;(void)e; return -1; }
NOFN(7)(int a, int b, int c, int d, int e, int f, int g) { (void)a;(void)b;(void)c;(void)d;(void)e;(void)f;(void)g; return -1; }
NOFN(8)(int a, int b, int c, int d, int e, int f, int g, int h) { (void)a;(void)b;(void)c;(void)d;(void)e;(void)f;(void)g;(void)h; return -1; }
NOFN(9)(int a, int b, int c, int d, int e, int f, int g, int h, int i) { (void)a;(void)b;(void)c;(void)d;(void)e;(void)f;(void)g;(void)h;(void)i; return -1; }
NOFN(10)(int a, int b, int c, int d, int e, int f, int g, int h, int i, int j) { (void)a;(void)b;(void)c;(void)d;(void)e;(void)f;(void)g;(void)h;(void)i;(void)j; return -1; }
static LONG WINAPI x_tex(void *d, uint32_t a, uint32_t b, uint32_t c, uint32_t e, uint32_t f, uint32_t p, void **pp) { return ((LONG (WINAPI *)(void *, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, void **, void *))vt_dev[23])(d, a, b, c, e, f, p, pp, NULL); }
static void dRelease(int i) { Obj *o = OBJ[i]; if (o) { gcall(o->vt[2], 1, o); OBJ[i] = NULL; } }
static void take(int i, void *o) { OBJ[i] = o; OBJID[i] = ((Obj *)o)->id; }

/* ---- sound ---- */
static int st_open, st_dead_use; typedef struct { int open, paused, ended, age; } Strm;
static void *WINAPI a_open(void *d, const char *n, int m) { Strm *s = calloc(1, sizeof *s); (void)d;(void)n;(void)m; s->open = 1; ++st_open; return s; }
static void WINAPI a_close(Strm *s) { CHECK(s->open, "stream closed twice"); s->open = 0; --st_open; }
static void WINAPI a_pause(Strm *s, int on) { if (!s->open) ++st_dead_use; s->paused = on; }
static void WINAPI a_one(void *s) { (void)s; }
static TCALL void g_stop(uint8_t *owner) { uint8_t **pch = (uint8_t **)(owner + 0x58); if (*pch) { *(void **)*pch = NULL; *pch = NULL; } }
static TCALL void g_streamstop(uint8_t *o) { if (*(void **)(o + 12)) gcall(SLOTFN(0x6A2544), 1, *(void **)(o + 12)); *(void **)(o + 12) = NULL; o[0xD4] = 0; }
static void WINAPI a_init(void *s, int a, int b) { (void)s; CHECK(a == 3 && b == 0, "sample init"); }

/* ---- pause and replay file ---- */
static int sound_paused;
static TCALL void __attribute__((noinline)) g_pause(uint8_t *self, int on) { CHECK(self == P(0x779A08), "pause object"); self[0x14] = (uint8_t)on; }
static TCALL void g_sndoff(void *s) { CHECK(s == P(0x863DD8), "sound pause object"); sound_paused = 1; }
static TCALL void g_sndon(void *s) { (void)s; sound_paused = 0; }
/* the replay: a real file, written through a FILE record like the C runtime's, its buffer on the game heap */
static HANDLE vcr;
static uint32_t fnumbers(void) { LARGE_INTEGER p, z = { .QuadPart = 0 }; SetFilePointerEx(vcr, z, &p, FILE_CURRENT); return (uint32_t)p.QuadPart / 4 + (uint32_t)((FILE5[0] - FILE5[2]) / 4); }
static void fflush_(void) { DWORD n = FILE5[0] - FILE5[2], w; if (n) { WriteFile(vcr, (void *)(uintptr_t)FILE5[2], n, &w, NULL); CHECK(w == n, "file write"); } FILE5[0] = FILE5[2]; FILE5[1] = 256; }
static void fput4(uint32_t v)
{
    if (!FILE5[2]) { uint8_t *b = gAlloc(256); FILE5[2] = FILE5[0] = (uint32_t)(uintptr_t)b; FILE5[1] = 256; }
    if (!FILE5[1]) fflush_();
    memcpy((void *)(uintptr_t)FILE5[0], &v, 4); FILE5[0] += 4; FILE5[1] -= 4;
}

static DWORD WINAPI other(void *block)
{
    uint32_t n0 = 0;
    while (!quit) {
        uint32_t n = 40 + GetTickCount() % 300, k; uint8_t *p = gAlloc(n); if (!p) return 1;
        memset(p, (int)n, n); ((uint32_t *)block)[5]++; Sleep(2);
        for (k = 0; k < n; k++) n0 += p[k] != (uint8_t)n;
        gFree(p);
    }
    return n0;
}
static void step(void)                                        /* one frame of game time, a pure function of game memory */
{
    uint32_t f = FRAME; int j;
    CHECK(DEVST == dev_state, "device state differs from what the game believes");
    for (j = 0; j < 60; j++) {
        uint32_t i = 30 + rnd() % (NBLK - 30), n = 9 + rnd() % 500, how = rnd() % 4, seed = rnd(); Head h = head(i);
        CHECK(good(i, ~0u), "block content");
        if (how == 3) continue;
        SUM -= mix(i, h);
        if (how == 0) { gFree(TAB[i]); fill(i, gAlloc(n), n, seed); }
        else if (how == 1) { TAB[i] = gReAlloc(TAB[i], n); CHECK(good(i, n < h.n ? n : h.n), "realloc content"); fill(i, TAB[i], n, seed); }
        else fill(i, TAB[i], h.n, seed);
    }
    if (f % 50 == 0) { uint32_t i = f / 50 % 30; Head h = head(i); SUM -= mix(i, h); fill(i, TAB[i], h.n, rnd()); }   /* a big block */
    { void *o = NULL; dRelease(0); gcall(vt_dev[26], 7, &dev_vt, 64, 0, 0, 0, &o, 0); take(0, o); }                  /* one buffer per frame */
    if (rnd() % 8 == 0) { void *o = NULL; int i = 1 + (int)(rnd() % (NOBJ - 1)); dRelease(i); if (rnd() & 1) gcall(SLOTFN(0x6A24A0), 8, &dev_vt, 1, 1, 1, 0, 21, 1, &o); else gcall(vt_dev[23], 9, &dev_vt, 1, 1, 1, 0, 21, 1, &o, 0); take(i, o); }
    if (rnd() % 8 == 0) { int i = 1 + (int)(rnd() % (NOBJ - 1)), k = 1 + (int)(rnd() % (NOBJ - 1)); if (OBJ[i] && i != k) { dRelease(k); gcall(((Obj *)OBJ[i])->vt[1], 1, OBJ[i]); take(k, OBJ[i]); } }
    if (OBJ[5] && ((Obj *)OBJ[5])->kind == 0) { void *s = NULL; gcall(((Obj *)OBJ[5])->vt[18], 3, OBJ[5], 0, &s); gcall(((Obj *)s)->vt[2], 1, s); }
    for (j = 0; j < NOBJ; j++) if (OBJ[j]) CHECK(((Obj *)OBJ[j])->refs > 0 && ((Obj *)OBJ[j])->id == OBJID[j], "game points to a dead Direct3D object");
    if (rnd() % 100 == 0) { if (STRM) gcall(SLOTFN(0x6A2544), 1, STRM); STRM = gcall(SLOTFN(0x6A2540), 3, 0, "x", 0); }
    if (f % 90 == 40) { g_streamstop(SOBJ); *(void **)(SOBJ + 12) = gcall(SLOTFN(0x6A2540), 3, 0, "y", 0); SOBJ[0xD4] = 1; }
    if (f % 70 == 30) { if (MTX) gcall(SLOTFN(0x6A21EC), 1, MTX); MTX = gcall(SLOTFN(0x6A21E8), 3, 0, 0, 0); }
    if (MTX && f % 5 == 0) { CHECK(WaitForSingleObject(MTX, 0) == WAIT_OBJECT_0, "game uses a closed mutex"); ReleaseMutex(MTX); }
    if (STRM) CHECK(((Strm *)STRM)->open, "game points to a closed stream");
    if (rnd() % 5 == 0) dev_state = DEVST = rnd();
    fput4(f);
    { uint8_t *ch = *(uint8_t **)(G(uint8_t *, 0xB3B090) + 0x5C), *own = G(uint8_t *, 0x9A002C); *(uint8_t **)(own + 0x58) = ch; *(void **)ch = own; }
    FRAME = f + 1; CLK = CLK + 0.025;
}
static void jump(uint32_t va, void *fn) { uint8_t *p = P(va); int32_t d = (int32_t)((uint8_t *)fn - (p + 5)); p[0] = 0xE9; memcpy(p + 1, &d, 4); }

int main(int argc, char **argv)
{
    unsigned N = (unsigned)atoi(argv[2]), secs = (unsigned)atoi(argv[3]), i, loop, rewinds = 0, compared = 0, released = 0, repeat = 0, resets = 0; uint32_t seed = (uint32_t)atoi(argv[4]);
    static const uint8_t code[] = { 0x55,0x8B,0xEC,0x8B,0x4D,0x0C,0x85,0xC9,0x74,0x07,0xFF,0x74,0x8D,0x0C,0x49,0xEB,0xF5,0xFF,0x55,0x08,0xC9,0xC3 };
    HMODULE m = LoadLibraryA(argv[1]), k = GetModuleHandleA("kernel32"); if (!m) return 1;
    void *(__cdecl *info)(unsigned) = (void *)GetProcAddress(m, "GetPluginObjectInfo"); void (__cdecl *setbase)(uintptr_t) = (void *)GetProcAddress(m, "TestSetBase");
    void (__cdecl *key)(int, int) = (void *)GetProcAddress(m, "TestKey"); int (__cdecl *layout)(uintptr_t) = (void *)GetProcAddress(m, "TestLayout"); Found *(__cdecl *found)(void) = (void *)GetProcAddress(m, "TestFound");
    if (argc > 5) {                                           /* mapped with its addresses moved, never run */
        FILE *f = fopen(argv[5], "rb"); static uint8_t head[0x1000]; uint8_t *b; if (!f || fread(head, 1, 0x1000, f) != 0x1000) { puts("no program"); return 1; }
        IMAGE_NT_HEADERS32 *nt = (void *)(head + ((IMAGE_DOS_HEADER *)head)->e_lfanew); IMAGE_SECTION_HEADER *sec = IMAGE_FIRST_SECTION(nt);   /* laid out as data, never run */
        b = VirtualAlloc(NULL, nt->OptionalHeader.SizeOfImage, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); memcpy(b, head, 0x1000);
        for (i = 0; i < nt->FileHeader.NumberOfSections; i++) if (memcmp(sec[i].Name, ".text", 6)) { DWORD n = sec[i].SizeOfRawData < sec[i].Misc.VirtualSize ? sec[i].SizeOfRawData : sec[i].Misc.VirtualSize; fseek(f, (long)sec[i].PointerToRawData, SEEK_SET); CHECK(fread(b + sec[i].VirtualAddress, 1, n, f) == n, "section"); }
        fclose(f);
        int ok = layout((uintptr_t)b); printf("fixed places in the real program: %s\n", ok ? "as expected" : "DIFFER"); if (!ok) ++bad;
        VirtualFree(b, 0, MEM_RELEASE);
    }
    HMODULE mss = LoadLibraryA("mss32.dll"); int (__cdecl *depth)(void) = mss ? (void *)GetProcAddress(mss, "lock_depth") : NULL; if (!depth) { puts("no stand-in for mss32.dll"); return 1; }
    img = VirtualAlloc(NULL, 0xC00000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE); heap = HeapCreate(0, 0x1000, 0);
    memcpy(P(0x500000), code, sizeof code); { void *c = P(0x500000); memcpy(&gcall, &c, 4); }
    G(HANDLE, 0xB79730) = heap;
    static const struct { uint32_t va; const char *n; } imp[] = { {0x6A20D0,"HeapAlloc"}, {0x6A2178,"HeapReAlloc"}, {0x6A2108,"HeapFree"}, {0x6A21E8,"CreateMutexA"}, {0x6A21EC,"CloseHandle"}, {0x6A2260,"CreateFileA"} };
    for (i = 0; i < 6; i++) G(void *, imp[i].va) = (void *)GetProcAddress(k, imp[i].n);
    G(void *, 0x6A2540) = (void *)a_open; G(void *, 0x6A2544) = (void *)a_close; G(void *, 0x6A254C) = (void *)a_one; G(void *, 0x6A250C) = (void *)a_pause;
    G(void *, 0x6A252C) = (void *)a_one; G(void *, 0x6A2530) = (void *)a_init; G(void *, 0x6A24A0) = (void *)x_tex; G(void *, 0x6A24E4) = (void *)v_no7; G(void *, 0x6A2498) = (void *)v_no9;
    jump(0x460BC0, (void *)g_pause); jump(0x5697A0, (void *)g_sndoff); jump(0x5697C0, (void *)g_sndon); jump(0x566700, (void *)g_stop); jump(0x5672F0, (void *)g_streamstop); jump(0x651380, (void *)other);
    G(uint32_t, 0x714008 + 8) = V(0x566700); G(uint32_t, 0x714080 + 12) = V(0x5672F0);
    *found() = (Found){ .set_pause = 0x460BC0, .sound_pause = 0x5697A0, .sound_resume = 0x5697C0, .game = 0x779A08, .session = 0x779A14, .phase = 0x779A18, .paused = 0x779A1C, .sound_mgr = 0x863DD8, .sound_driver = 0xB3B090,
        .net = 0xB06F20, .mp_offset = 0x162E0, .heap = 0xB79730, .clock_game = 0x77A9A4, .clock_real = 0x77A9AC, .timers = { 0xB70008, 0xB70004 }, .ntimers = { 0x86A010, 0x86A00C }, .recorder = 0x9B0000 };
    for (i = 0; i < 119; i++) vt_dev[i] = (void *)v_no2;
    static const uint8_t n3[] = { 38,59,64,86,91,93,106,118 }, n7[] = { 27,36 }, n9[] = { 28,29 }; for (i = 0; i < 8; i++) vt_dev[n3[i]] = (void *)v_no3; for (i = 0; i < 2; i++) { vt_dev[n7[i]] = (void *)v_no7; vt_dev[n9[i]] = (void *)v_no9; }
    vt_dev[93] = (void *)v_no2; vt_dev[101] = (void *)v_no5; vt_dev[24] = (void *)v_no10; vt_dev[25] = (void *)v_no8;
    vt_dev[0] = (void *)v_qi; vt_dev[1] = (void *)v_ref; vt_dev[2] = (void *)v_ref; vt_dev[16] = (void *)v_reset; vt_dev[17] = (void *)v_present; vt_dev[18] = (void *)v_back; vt_dev[23] = (void *)v_tex; vt_dev[26] = (void *)v_vb; vt_dev[35] = (void *)v_fill; vt_dev[59] = (void *)v_block;
    for (i = 0; i < 4; i++) { vt_obj[i][1] = (void *)o_addref; vt_obj[i][2] = (void *)o_release; vt_obj[i][18] = (void *)o_level; }
    vt_obj[2][4] = (void *)b_capture; vt_obj[2][5] = (void *)b_apply; vt_obj[3][12] = (void *)s_desc; backbuf.vt = vt_obj[3]; backbuf.refs = 1;
    uint8_t *net = calloc(1, 0x20000), *ren = calloc(1, 0x2600); G(void *, 0xB06F24) = net; (void)ren;
    setbase((uintptr_t)img);
    void *o = (void *)CALL(info(0), 0x1C); CHECK(CALL(info(0), 0x10) == 9 && CALL(info(0), 0x18) == 3, "loader numbers"); if (!(seed & 1)) CALL(o, 0x18);   /* odd seeds: the game has its memory before the plugin starts */

    RNG = seed * 2654435761u | 1; NBLK = N; TAB = gAlloc(N * 4); OBJ = gAlloc(NOBJ * 4); OBJID = gAlloc(NOBJ * 4); memset(OBJ, 0, NOBJ * 4); memset(OBJID, 0, NOBJ * 4);
    for (i = 0; i < N; i++) { uint32_t n = i < 30 ? 1u << 20 : 9 + rnd() % 500; uint8_t *p = gAlloc(n); if (!p) { puts("heap full"); return 1; } fill(i, p, n, rnd()); }
    if (seed & 1) CALL(o, 0x18);
    char vname[MAX_PATH]; GetTempPathA(sizeof vname - 40, vname); sprintf(vname + strlen(vname), "rf_test_%lu__vcr1.tmp", GetCurrentProcessId());
    vcr = gcall(SLOTFN(0x6A2260), 7, vname, GENERIC_READ | GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0); CHECK(vcr != INVALID_HANDLE_VALUE, "replay file"); FILE5[3] = 0x80; FILE5[4] = 5;
    uint8_t *drv = gAlloc(0x100), *ch = gAlloc(20 * 8), *own = gAlloc(0x60), *so = gAlloc(0x100); uint32_t *node = gAlloc(12); memset(drv, 0, 0x100); memset(ch, 0, 160); memset(own, 0, 0x60); memset(so, 0, 0x100);
    *(uint32_t *)drv = V(0x7140A4); *(uint32_t *)own = V(0x714008); *(uint32_t *)so = V(0x714080); node[0] = (uint32_t)(uintptr_t)so; node[1] = 0; G(void *, 0x9A002C) = own; SOBJ = so;
    G(void *, 0xB3B090) = drv; *(void **)(drv + 0x20) = node; *(void **)(drv + 0x5C) = ch; *(int *)(drv + 0x60) = 8; ch[20 + 16] = 0;
    uint8_t *timers = gAlloc(0x60), *timers2 = gAlloc(0xC0); memset(timers, 0, 0x60); memset(timers2, 0, 0xC0); G(void *, 0xB70008) = timers; G(int, 0x86A010) = 1; G(void *, 0xB70004) = timers2; G(int, 0x86A00C) = 2;
    uint32_t *shared = gAlloc(256); memset(shared, 0, 256); HANDLE th = CreateThread(0, 0, (LPTHREAD_START_ROUTINE)P(0x651380), shared, 0, 0);
    unsigned total = secs * 40 + 100; uint64_t *hist = calloc(total + 100, 8); uint32_t *hrng = calloc(total + 100, 4);

    CALL(o, 0x20); G(int, 0x779A0C) = 5; G(int, 0x779A14) = 7; G(int, 0x9B0000) = 1; uint32_t x = seed * 777 + 5, wait = 300, hold = 0, presses = 0, mode = 0, keyup = 0; double lastclk = 0;
    for (loop = 0; FRAME < secs * 40; loop++) {
        double c = CLK; int paused;
        G(int, 0x779A18) = c < 1 ? 2 : c < 6 ? 4 : c > secs - 2 ? 8 : 5;
        *(uint32_t *)(timers + 0x30) = loop; *(uint32_t *)(timers2 + 0x90) = ~loop;
        paused = G(uint8_t, 0x779A1C);
        if (!paused) {
            uint32_t f = FRAME;
            if (hist[f]) { CHECK(hist[f] == SUM && hrng[f] == RNG, "history repeats differently"); ++repeat; } else { hist[f] = SUM; hrng[f] = RNG; }
            step();
        }
        gcall(vt_dev[17], 5, &dev_vt, 0, 0, 0, 0);
        x = x * 1103515245 + 12345; unsigned dice = x >> 16;
        if (keyup) { key('R', 0); key('W', 0); key(VK_CONTROL, 0); key(VK_SHIFT, 0); keyup = 0; }
        else if (!hold && !paused && --wait == 0) { key('R', 1); key(VK_CONTROL, 1); key(VK_SHIFT, 1); keyup = 1; presses = 1 + dice % 3; mode = dice / 3 % 3; wait = 250 + dice % 700; hold = 1; }
        else if (hold && !paused) { hold = 0; }
        else if (hold && ++hold % 12 == 0) {
            if (--presses) { key('R', 1); key(VK_CONTROL, 1); key(VK_SHIFT, 1); keyup = 1; }
            else { if (mode == 0) G(uint8_t, 0x779A1C) = 0; else { key('W', 1); keyup = 1; } presses = 1; }
        }
        if (!paused && *(void **)(so + 12) && ++(*(Strm **)(so + 12))->age > 60) { (*(Strm **)(so + 12))->ended = 1; so[0xD4] = 0; }   /* played to its end; the game is told */
        lastclk = CLK;
        if (CALL(o, 0x30) & 0xFF) CHECK(0, "wants graphics");
        CHECK(depth() == 0, "sound lock left closed");
        if (CLK < lastclk) {                                  /* a rewind: everything must be as it was at that frame */
            uint32_t f = FRAME; ++rewinds;
            CHECK(G(uint8_t, 0x779A1C) == 1 && sound_paused, "not paused after a rewind");
            CHECK(hist[f] == SUM && hrng[f] == RNG, "statics after a rewind");
            if (N <= 100000 || rewinds % 4 == 0) { CHECK(full_sum() == SUM, "heap after a rewind"); ++compared; }
            for (i = 0; i < NOBJ; i++) if (OBJ[i]) CHECK(((Obj *)OBJ[i])->refs > 0 && ((Obj *)OBJ[i])->id == OBJID[i], "dead Direct3D object after a rewind");
            CHECK(fnumbers() == f, "replay position"); { LARGE_INTEGER p, z = { .QuadPart = 0 }, e; SetFilePointerEx(vcr, z, &p, FILE_CURRENT); GetFileSizeEx(vcr, &e); CHECK(p.QuadPart == e.QuadPart, "replay file length"); }
            { Strm *s = *(Strm **)(so + 12); CHECK(!s || s->open, "game points to a closed stream"); CHECK(!so[0xD4] || (s && !s->ended), "a stream that had ended still counts as playing"); released += !so[0xD4]; } CHECK(dev_state == DEVST, "device state after a rewind"); CHECK(!*(void **)ch && !*(void **)(own + 0x58), "sound channels");
            CHECK(*(uint32_t *)(timers + 0x30) == loop && *(uint32_t *)(timers2 + 0x90) == ~loop, "live values were wound back");
        }
        if (loop % 2500 == 2499) { gcall(vt_dev[16], 2, &dev_vt, 0); ++resets; }
        if (loop % 8 == 0) Sleep(1);
    }
    quit = 1; WaitForSingleObject(th, 5000); DWORD tb = 9; GetExitCodeThread(th, &tb);
    CHECK(full_sum() == SUM, "heap at the end"); fflush_(); { uint32_t *d = calloc(FRAME + 1, 4); DWORD got = 0; SetFilePointer(vcr, 0, NULL, FILE_BEGIN); ReadFile(vcr, d, FRAME * 4 + 4, &got, NULL); CHECK(got == FRAME * 4, "replay file size"); for (i = 0; i < FRAME; i++) CHECK(d[i] == i, "replay file order"); }
    CALL(o, 0x24); G(int, 0x779A0C) = 6; gcall(SLOTFN(0x6A21EC), 1, vcr); DeleteFileA(vname); g_streamstop(so); if (MTX) gcall(SLOTFN(0x6A21EC), 1, MTX); gFree((void *)(uintptr_t)FILE5[2]); for (i = 0; i < N; i++) if (i % 3 == 0) { gFree(TAB[i]); TAB[i] = NULL; }
    for (i = 0; i < NOBJ; i++) dRelease((int)i);
    if (STRM) gcall(SLOTFN(0x6A2544), 1, STRM);
    CALL(o, 4); FreeLibrary(m);
    for (i = 0; i < N; i++) if (TAB[i]) gFree(TAB[i]);
    void *last[] = { TAB, OBJ, OBJID, drv, ch, own, so, node, timers, timers2, shared }; for (i = 0; i < 11; i++) gFree(last[i]);
    PROCESS_HEAP_ENTRY e = {0}; unsigned left = 0; while (HeapWalk(heap, &e)) left += (e.wFlags & PROCESS_HEAP_ENTRY_BUSY) != 0;
    CHECK(!left, "heap blocks leaked"); CHECK(g_live - g_blocks_live == 0, "Direct3D objects leaked"); CHECK(st_open == 0, "streams leaked"); CHECK(!st_dead_use, "closed stream used");
    CHECK(tb == 0, "other thread damaged"); CHECK(HeapValidate(heap, 0, NULL), "heap invalid"); CHECK(rewinds > 3, "too few rewinds"); CHECK(backbuf.refs == 1, "back buffer reference"); CHECK(g_fills > 0, "no message");
    printf("%s: %u rewinds (%u compared in full), %u frames played again identically, %u resets, %u ended streams, %u blocks / %d objects / %d streams leaked%s%s\n", bad ? "FAIL" : "PASS", rewinds, compared, repeat, resets, released, left, g_live - g_blocks_live, st_open, bad ? ", first: " : "", bad ? first_bad : "");
    return bad != 0;
}
