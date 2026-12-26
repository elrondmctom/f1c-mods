/* The engine under the conditions of the 827 MB race: 1.6 million blocks, about 4,400 written pages all over them and
 * 75,000 surviving new blocks per point, and only about 700 MB of address space left.
 * usage: bench_big.exe <helpers> <points> <ms of work per frame> */
#include "../snap_core.h"
#include "../page_track.h"
#include <stdio.h>
#include <stdlib.h>
#define N 1590000
static HANDLE h; static void rf(void *p) { HeapFree(h, 0, p); }
static double now(void) { LARGE_INTEGER a, f; QueryPerformanceCounter(&a); QueryPerformanceFrequency(&f); return (double)a.QuadPart * 1000.0 / (double)f.QuadPart; }
static unsigned freemb(void) { MEMORYSTATUSEX m = { .dwLength = sizeof m }; GlobalMemoryStatusEx(&m); return (unsigned)(m.ullAvailVirtual >> 20); }
static uint8_t pg[TR_PAGES], stat[8500000]; static uint8_t *p[N]; static uint32_t len[N];
static unsigned rnd(void) { static uint32_t x = 99; x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
static void clean(void) { unsigned a, b; tr_query(pg, 1, &a, &b); }
int main(int c, char **v)
{
    static Snap s; uint32_t u[4] = {0}; int i, k, j, g, pts = atoi(v[2]); double t, a, all = 0, mx = 0, tq = 0, w, wsum = 0, wmax = 0, ms = atof(v[3]); unsigned rg, wr, wn = 0; (void)c;
    sn_threads((unsigned)atoi(v[1])); if (!tr_init()) return 1;
    h = HeapCreate(0, 0, 0); s.page = pg; s.after_restore = clean; s.nstat = 1; s.stat[0] = (SnRange){ stat, sizeof stat };
    tr_enter(); for (i = 0; i < N; ++i) { len[i] = i < 45 ? 7u << 20 : 8 + rnd() % 580; if (!(p[i] = HeapAlloc(h, 0, len[i]))) { puts("game heap full"); return 1; } memset(p[i], i, len[i]); } tr_leave();
    while (freemb() > 1290) if (!VirtualAlloc(NULL, 16u << 20, MEM_RESERVE, PAGE_NOACCESS)) break;      /* as full as the game */
    printf("before: %u MB free; ", freemb()); t = now(); if (!sn_arm(&s, 12, 1000ull << 20, rf)) return 1;
    for (i = 0; i < N; ++i) if (!sn_add_block(&s, p[i], len[i])) return 1;
    if (!sn_reserve(&s, 1100000)) { puts("no room to reserve"); return 1; }
    tr_query(pg, 1, &rg, &wr); if (!sn_capture(&s, 0, u)) { puts("first copy failed"); return 1; }
    printf("first copy %.0f ms, %u MB free\n", now() - t, freemb());
    for (k = 0; k < pts; ++k) {
        int pre = !s.pending;
        for (j = 0; j < 3000; ++j) { i = (int)(rnd() % (N - 45)) + 45; memset(p[i], (int)rnd(), len[i]); }
        for (j = 0; j < 75000; ++j) { i = 600000 + (int)(rnd() % 300000); if (!sn_free_block(&s, p[i])) HeapFree(h, 0, p[i]); len[i] = 8 + rnd() % 60; tr_enter(); p[i] = HeapAlloc(h, 0, len[i]); tr_leave(); memset(p[i], j, len[i]); sn_add_block(&s, p[i], len[i]); }
        tr_query(pg, 1, &rg, &wr);
        if (pre && sn_pre(&s)) { while (s.pre_at < s.staged) sn_pre_work(&s, ms); for (j = 0; j < 100; ++j) { i = (int)(rnd() % (N - 45)) + 45; memset(p[i], (int)rnd(), len[i]); } }
        if (pre) sn_pre_done(&s, pg);
        t = now(); tr_query(pg, !pre, &rg, &wr); a = now(); tq += a - t; if (!sn_capture(&s, k + 1, u)) { printf("point %d failed\n", k); return 1; } t = now() - t; all += t; if (t > mx) mx = t;
        for (;;) { int done; a = now(); done = sn_work(&s, ms); w = now() - a; wsum += w; ++wn; if (w > wmax) wmax = w; if (done) break; if (s.failed) { printf("failed %d\n", s.failed); return 1; } for (g = 0; g < 3; ++g) { i = (int)(rnd() % (N - 45)) + 45; memset(p[i], 7, len[i]); } }
        for (g = 0; g < 2000; ++g) sn_trim(&s, 50);
        if (k % 8 == 7) printf("after %d points: %u MB free, undo %u MB, last point %.1f ms, %u KB copied\n", k + 1, freemb(), (unsigned)(s.undo_bytes >> 20), t, (unsigned)s.ncopy * 4);
    }
    t = now(); tr_query(pg, 1, &rg, &wr); uint32_t miss = sn_verify(&s); double tv = now() - t;
    t = now(); int ok = sn_restore(&s, s.next - 1); double tr = now() - t;
    printf("point average %.1f ms, longest %.1f ms (page query %.1f); work per point %.1f ms in %u slices, longest slice %.2f ms; check %.0f ms, %u missed; rewind %.0f ms, ok %d; free %u MB\n",
           all / pts, mx, tq / pts, wsum / pts, wn / (unsigned)pts, wmax, tv, (unsigned)miss, tr, ok, freemb());
    return !ok || miss;
}
