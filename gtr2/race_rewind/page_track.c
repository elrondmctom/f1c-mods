#include "page_track.h"
#include "f1c_hook.h"
#include <string.h>
#include <tlhelp32.h>

typedef LONG (NTAPI *AllocFn)(HANDLE, void **, ULONG_PTR, SIZE_T *, ULONG, ULONG);
typedef struct { uint8_t *b; SIZE_T n; int known; uint32_t round; } Region;
static F1CDetour g_hook;
static DWORD g_tls = TLS_OUT_OF_INDEXES;
static CRITICAL_SECTION g_lock;          /* leaf lock: no heap calls inside */
static Region g_reg[4096];
static unsigned g_nreg;

static void add_region(uint8_t *b, SIZE_T n)
{
    unsigned i;
    EnterCriticalSection(&g_lock);
    for (i = g_nreg; i-- > 0;)           /* stale entry of released memory */
        if (g_reg[i].b < b + n && b < g_reg[i].b + g_reg[i].n) g_reg[i] = g_reg[--g_nreg];
    if (g_nreg < 4096) g_reg[g_nreg++] = (Region){ b, n, 0, 0 };
    LeaveCriticalSection(&g_lock);
}
static LONG NTAPI my_alloc(HANDLE p, void **b, ULONG_PTR z, SIZE_T *n, ULONG t, ULONG prot)
{
    AllocFn real = (AllocFn)g_hook.trampoline;
    if (p == (HANDLE)-1 && ((t & MEM_RESERVE) || !*b)) {
        DWORD err = GetLastError(); void *on = TlsGetValue(g_tls);
        SetLastError(err);
        if (on) {
            void *b0 = *b; SIZE_T n0 = *n;
            LONG r = real(p, b, z, n, t | MEM_RESERVE | MEM_WRITE_WATCH, prot);
            if (r >= 0) { add_region(*b, *n); return r; }
            *b = b0; *n = n0;
        }
    }
    return real(p, b, z, n, t, prot);
}
int tr_init(void)
{
    static const uint8_t want[5] = { 0xB8, 0x18, 0, 0, 0 };   /* mov eax, service number */
    HMODULE nt = GetModuleHandleA("ntdll.dll");
    void *f = nt ? (void *)GetProcAddress(nt, "NtAllocateVirtualMemory") : NULL;
    if (!f || memcmp(f, want, 5) || (g_tls = TlsAlloc()) == TLS_OUT_OF_INDEXES) return 0;
    InitializeCriticalSection(&g_lock);
    if (f1c_detour_install_internal(&g_hook, f, my_alloc, want, 5, 1) == F1C_DETOUR_OK) return 1;
    TlsFree(g_tls); g_tls = TLS_OUT_OF_INDEXES;
    return 0;
}
void tr_enter(void) { if (g_tls != TLS_OUT_OF_INDEXES) TlsSetValue(g_tls, (void *)1); }
void tr_leave(void) { if (g_tls != TLS_OUT_OF_INDEXES) { DWORD e = GetLastError(); TlsSetValue(g_tls, NULL); SetLastError(e); } }

void tr_query(uint8_t *page, int fresh, unsigned *regions, unsigned *written)
{
    static void *hit[512];
    unsigned i, w = 0;
    if (fresh) memset(page, 0, TR_PAGES);
    EnterCriticalSection(&g_lock);
    for (i = g_nreg; i-- > 0;) {
        Region r = g_reg[i]; ULONG_PTR c, k, cap = r.n >> 12 < 512 ? r.n >> 12 : 512; ULONG gran; int first = 1;
        do {
            c = cap;                     /* WOW64 converts the whole buffer: keep it small */
            if (GetWriteWatch(WRITE_WATCH_FLAG_RESET, r.b, r.n, hit, &c, &gran) || gran != 4096) {
                memset(page + ((uintptr_t)r.b >> 12), 0, r.n >> 12);
                g_reg[i] = g_reg[--g_nreg];
                break;
            }
            if (first && (fresh || !r.known)) memset(page + ((uintptr_t)r.b >> 12), 1, r.n >> 12);
            first = 0; g_reg[i].known = 1;
            for (k = 0; k < c; ++k) page[(uintptr_t)hit[k] >> 12] = 2;
            w += (unsigned)c;
        } while (c == cap);
    }
    if (regions) *regions = g_nreg;
    LeaveCriticalSection(&g_lock);
    if (written) *written = w;
}

/* The same without starting a new period in Windows: later queries return these pages again. Costs the game nothing afterwards,
 * whereas after a reset its first write to every page is slow (measured: about 0.5 us each, all in one frame). */
void tr_query_keep(uint8_t *page, int fresh, unsigned *regions, unsigned *written)
{
    static void *hit[512]; unsigned i, w = 0;
    if (fresh) memset(page, 0, TR_PAGES);
    EnterCriticalSection(&g_lock);
    for (i = g_nreg; i-- > 0;) {
        Region r = g_reg[i]; uint8_t *at = r.b, *end = r.b + r.n; ULONG_PTR c, k; ULONG gran;
        if (fresh || !r.known) memset(page + ((uintptr_t)r.b >> 12), 1, r.n >> 12);
        g_reg[i].known = 1;
        while (at < end) {
            c = 512;
            if (GetWriteWatch(0, at, (SIZE_T)(end - at), hit, &c, &gran) || gran != 4096) {
                memset(page + ((uintptr_t)r.b >> 12), 0, r.n >> 12);
                g_reg[i] = g_reg[--g_nreg];
                break;
            }
            for (k = 0; k < c; ++k) page[(uintptr_t)hit[k] >> 12] = 2;
            w += (unsigned)c;
            if (c < 512) break;
            at = (uint8_t *)hit[511] + 4096;
        }
    }
    if (regions) *regions = g_nreg;
    LeaveCriticalSection(&g_lock);
    if (written) *written = w;
}
/* tr_query with fresh = 1 in slices: start = 1 begins; each call takes regions until about most pages were found written.
 * Returns 1 when every region had its turn. Until then page[] is incomplete. */
int tr_scan(uint8_t *page, int start, unsigned most, unsigned *written)
{
    static void *hit[512]; static uint32_t round; unsigned i, w = 0, looked = 0; int done = 1;
    if (start) { memset(page, 0, TR_PAGES); ++round; }
    EnterCriticalSection(&g_lock);
    for (i = g_nreg; i-- > 0;) {
        Region r = g_reg[i]; ULONG_PTR c, k; ULONG gran;
        if (r.round == round) continue;
        if (w >= most || looked >= most / 16 + 1) { done = 0; break; }
        ++looked; g_reg[i].round = round; g_reg[i].known = 1;
        memset(page + ((uintptr_t)r.b >> 12), 1, r.n >> 12);
        do {
            c = 512;
            if (GetWriteWatch(WRITE_WATCH_FLAG_RESET, r.b, r.n, hit, &c, &gran) || gran != 4096) {
                memset(page + ((uintptr_t)r.b >> 12), 0, r.n >> 12);
                g_reg[i] = g_reg[--g_nreg];
                break;
            }
            for (k = 0; k < c; ++k) page[(uintptr_t)hit[k] >> 12] = 2;
            w += (unsigned)c;
        } while (c == 512);
    }
    LeaveCriticalSection(&g_lock);
    if (written) *written += w;
    return done;
}

int tr_tracked(const void *base)
{
    unsigned i; int r = 0;
    EnterCriticalSection(&g_lock);
    for (i = 0; i < g_nreg; ++i) if ((const uint8_t *)base >= g_reg[i].b && (const uint8_t *)base < g_reg[i].b + g_reg[i].n) r = 1;
    LeaveCriticalSection(&g_lock);
    return r;
}
/* While the others stand still: system calls only, nothing that takes a lock of this process. */
unsigned tr_why[8];                                      /* regions refused, by reason; last: Windows error */
static SIZE_T adopt_one(uint8_t *b, int *lost)
{
    static struct { uint8_t *a; SIZE_T n; DWORD prot; } run[2048]; DWORD was;
    AllocFn nt = (AllocFn)g_hook.trampoline; MEMORY_BASIC_INFORMATION m; unsigned nr = 0, i; uint8_t *p, *v, *q; SIZE_T total = 0, com = 0, n; HANDLE h; void *a; int ok, t;
    ULONG_PTR c = 1; ULONG g; void *hit[1];
    for (p = b; VirtualQuery(p, &m, sizeof m) && m.AllocationBase == b && m.State != MEM_FREE; p += m.RegionSize) {
        if (m.Type != MEM_PRIVATE || m.AllocationProtect != PAGE_READWRITE) { ++tr_why[0]; return 0; }
        if (m.State == MEM_COMMIT) {
            if ((m.Protect != PAGE_READWRITE && m.Protect != PAGE_NOACCESS) || nr == 2048) { ++tr_why[nr == 2048 ? 2 : 1]; return 0; }
            run[nr].a = p; run[nr].prot = m.Protect; run[nr++].n = m.RegionSize; com += m.RegionSize;
        }
        total += m.RegionSize;
    }
    if (!total || !com) return 0;
    if (!GetWriteWatch(0, b, total, hit, &c, &g)) { if (g_nreg == 4096) return 0; g_reg[g_nreg++] = (Region){ b, total, 0, 0 }; return com; }   /* trackable already */
    if (g_nreg == 4096 || !(h = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, (DWORD)com, NULL))) { ++tr_why[3]; tr_why[7] = GetLastError(); return 0; }
    if (!(v = MapViewOfFile(h, FILE_MAP_WRITE, 0, 0, 0))) { ++tr_why[4]; tr_why[7] = GetLastError(); CloseHandle(h); return 0; }
    for (i = 0, q = v; i < nr; q += run[i++].n) {
        if (run[i].prot != PAGE_READWRITE && !VirtualProtect(run[i].a, run[i].n, PAGE_READWRITE, &was)) break;   /* the heap's guard pages */
        memcpy(q, run[i].a, run[i].n);
    }
    if (i < nr) {                                           /* put the protection back, leave the region alone */
        ++tr_why[1];
        while (i--) if (run[i].prot != PAGE_READWRITE) VirtualProtect(run[i].a, run[i].n, run[i].prot, &was);
        UnmapViewOfFile(v); CloseHandle(h); return 0;
    }
    if (!VirtualFree(b, 0, MEM_RELEASE)) {
        ++tr_why[5]; tr_why[7] = GetLastError();
        for (i = 0; i < nr; ++i) if (run[i].prot != PAGE_READWRITE) VirtualProtect(run[i].a, run[i].n, run[i].prot, &was);
        UnmapViewOfFile(v); CloseHandle(h); return 0; }
    for (ok = 0, t = 0; !ok && t < 400; ++t) {
        a = b; n = total;
        ok = nt((HANDLE)-1, &a, 0, &n, MEM_RESERVE | (t < 200 ? MEM_WRITE_WATCH : 0), PAGE_READWRITE) >= 0;
        if (!ok) Sleep(1);
    }
    for (i = 0, q = v; ok && i < nr; q += run[i++].n) {
        a = run[i].a; n = run[i].n;
        ok = nt((HANDLE)-1, &a, 0, &n, MEM_COMMIT, PAGE_READWRITE) >= 0;
        if (ok) memcpy(run[i].a, q, run[i].n);
        if (ok && run[i].prot != PAGE_READWRITE) VirtualProtect(run[i].a, run[i].n, run[i].prot, &was);
    }
    UnmapViewOfFile(v); CloseHandle(h);
    if (!ok) { *lost = 1; return 0; }
    if (t > 200) { ++tr_why[6]; return 0; }
    g_reg[g_nreg++] = (Region){ b, total, 0, 0 };
    return com;
}
SIZE_T tr_adopt(uint8_t *const *base, unsigned n, unsigned *done, int *lost)
{
    static HANDLE thr[512]; unsigned nt = 0, i; SIZE_T all = 0, one; HANDLE s; THREADENTRY32 te = { .dwSize = sizeof te }; CONTEXT c;
    *done = 0; *lost = 0;
    if (g_tls == TLS_OUT_OF_INDEXES || !n || (s = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0)) == INVALID_HANDLE_VALUE) return 0;
    if (Thread32First(s, &te)) do {
        if (te.th32OwnerProcessID != GetCurrentProcessId() || te.th32ThreadID == GetCurrentThreadId()) continue;
        if (nt == 512) { while (nt) CloseHandle(thr[--nt]); CloseHandle(s); return 0; }
        if ((thr[nt] = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, te.th32ThreadID))) ++nt;
    } while (Thread32Next(s, &te));
    CloseHandle(s);
    EnterCriticalSection(&g_lock);
    for (i = 0; i < nt; ++i) {
        c.ContextFlags = CONTEXT_CONTROL;
        if (SuspendThread(thr[i]) == (DWORD)-1) { CloseHandle(thr[i]); thr[i] = NULL; }
        else GetThreadContext(thr[i], &c);                  /* returns once it really stands */
    }
    for (i = 0; i < n && !*lost; ++i) if ((one = adopt_one(base[i], lost))) { all += one; ++*done; }
    for (i = 0; i < nt; ++i) if (thr[i]) ResumeThread(thr[i]);
    LeaveCriticalSection(&g_lock);
    while (nt) if (thr[--nt]) CloseHandle(thr[nt]);
    return all;
}
