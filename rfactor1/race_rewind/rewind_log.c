/* rFactor 1 rewind, step 1: logging only. Reads game state, changes nothing, asks for no drawing or control.
 * For the Steam program (rFactor.orig.exe, linked 2015-02-28). GPL-3.0, see repository licence.
 * Plugin interface: ISI's public InternalsPlugin (version 3); order checked against the installed plugins and
 * the loader in "rFactor Dedicated.exe" (0x4D0B90, 0x4D1280). */
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <tlhelp32.h>
#include <psapi.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "find_code.h"

#define EXPORT __declspec(dllexport)
#define PROGRAM_STAMP 0x54F2342Fu    /* link time in the program header */
#define PROGRAM_SIZE  0x881000u

static uintptr_t g_base; static uint32_t g_stamp = PROGRAM_STAMP, g_size = PROGRAM_SIZE;
static HMODULE   g_self;
static HANDLE    g_thread, g_stop;
static FILE     *g_log;
static DWORD     g_t0;
static Found     g_f;
static int       g_all;
#define REAL(a) ((a) - 0x400000u + g_base)
#define AT(type, a) (*(volatile type *)REAL(a))

/* ---- log ---- */
static void say(const char *fmt, ...)
{
    va_list ap;
    if (!g_log) return;
    fprintf(g_log, "%9.3f  ", (GetTickCount() - g_t0) / 1000.0);
    va_start(ap, fmt); vfprintf(g_log, fmt, ap); va_end(ap);
    fputc('\n', g_log); fflush(g_log);
}
static int program_ok(void)
{
    const IMAGE_DOS_HEADER *d = (void *)g_base; const IMAGE_NT_HEADERS32 *nt;
    if (!fc_readable(d, 0x1000) || d->e_magic != IMAGE_DOS_SIGNATURE || d->e_lfanew > 0x800) return 0;
    nt = (void *)(g_base + d->e_lfanew);
    return nt->FileHeader.TimeDateStamp == g_stamp && nt->OptionalHeader.SizeOfImage == g_size;
}

/* ---- written by the game thread, read by the logger ---- */
#pragma pack(push, 4)
typedef struct {                     /* ScoringInfoV2 up to the weather values */
    char track[64]; int32_t session; float et, end_et; int32_t max_laps; float lap_dist; const char *results; int32_t cars;
    uint8_t phase; int8_t yellow, sector[3]; uint8_t start_light, red_lights, realtime;
    char names[96]; float cloud, rain, ambient, track_temp, wind[3], wet_on, wet_off;
} Scoring;
#pragma pack(pop)
_Static_assert(offsetof(Scoring, cars) == 0x58 && offsetof(Scoring, phase) == 0x5C && offsetof(Scoring, wet_off) == 228, "layout");
static volatile LONG g_enter, g_exit, g_begin, g_end, g_frames, g_slow, g_scorings, g_longest_us, g_other_thread;
static volatile DWORD g_game_thread; static volatile uint32_t g_caller;
static struct { int32_t session, cars, max_laps; float et; uint8_t phase, realtime; float rain, wet; } volatile g_sc;

/* ---- game state ---- */
typedef struct { int32_t session, phase, paused, mp, rt, sc_session, sc_phase, cars; } State;
static HANDLE game_heap(void)
{
    HANDLE h = g_f.heap ? AT(HANDLE, g_f.heap) : NULL, all[64]; DWORD n = GetProcessHeaps(64, all);
    for (DWORD i = 0; i < n && i < 64; i++) if (all[i] == h) return h;
    return NULL;
}
static int32_t mp_mode(void)
{
    uint8_t *o = g_f.mp_offset ? (uint8_t *)(uintptr_t)AT(uint32_t, g_f.net + 4) : NULL;
    return o && fc_readable(o + g_f.mp_offset, 4) ? *(volatile int32_t *)(o + g_f.mp_offset) : -1;
}
static void read_state(State *s)
{
    s->session = g_f.session ? AT(int32_t, g_f.session) : -1; s->phase = g_f.phase ? AT(int32_t, g_f.phase) : -1;
    s->paused = g_f.paused ? AT(uint8_t, g_f.paused) : -1; s->mp = mp_mode();
    s->rt = g_enter > g_exit; s->sc_session = g_sc.session; s->sc_phase = g_sc.phase; s->cars = g_sc.cars;
}
static double clock_at(uint32_t a) { return a ? AT(double, a) : -1; }

/* ---- memory ---- */
typedef struct { DWORD cb; SIZE_T allocated, committed, reserved, max_reserve; } HeapSum;
typedef BOOL (WINAPI *HeapSummaryFn)(HANDLE, DWORD, HeapSum *);

static void log_memory(void)
{
    static HeapSummaryFn summary; static int looked;
    MEMORY_BASIC_INFORMATION mi; uint8_t *p = NULL;
    SIZE_T priv = 0, image = 0, mapped = 0, free_total = 0, free_max = 0;
    HANDLE heap = game_heap();
    HeapSum hs = { sizeof hs, 0, 0, 0, 0 };
    if (!looked) { looked = 1; summary = (HeapSummaryFn)(void *)GetProcAddress(GetModuleHandleA("kernel32"), "HeapSummary");
                   if (!summary) summary = (HeapSummaryFn)(void *)GetProcAddress(GetModuleHandleA("kernelbase"), "HeapSummary"); }
    while (VirtualQuery(p, &mi, sizeof mi)) {
        if (mi.State == MEM_FREE) { free_total += mi.RegionSize; if (mi.RegionSize > free_max) free_max = mi.RegionSize; }
        else if (mi.State == MEM_COMMIT) {
            if (mi.Type == MEM_PRIVATE) priv += mi.RegionSize;
            else if (mi.Type == MEM_IMAGE) image += mi.RegionSize; else mapped += mi.RegionSize;
        }
        if ((uintptr_t)mi.BaseAddress + mi.RegionSize <= (uintptr_t)p) break;
        p = (uint8_t *)mi.BaseAddress + mi.RegionSize;
    }
    if (heap && summary && summary(heap, 0, &hs))
        say("  memory: game heap %u MB used, %u MB committed", (unsigned)(hs.allocated >> 20), (unsigned)(hs.committed >> 20));
    say("  memory: process private %u, image %u, mapped %u MB; address space free %u MB, largest piece %u MB",
        (unsigned)(priv >> 20), (unsigned)(image >> 20), (unsigned)(mapped >> 20), (unsigned)(free_total >> 20), (unsigned)(free_max >> 20));
}

/* Lists every block once; the game waits meanwhile, so this runs only a few times per race. */
static void walk_heap(const char *when)
{
    HANDLE heap = game_heap();
    PROCESS_HEAP_ENTRY e; unsigned n = 0, big = 0; SIZE_T bytes = 0, max = 0; DWORD err;
    LARGE_INTEGER f, a, b;
    if (!heap) { say("  heap walk (%s): no heap handle", when); return; }
    QueryPerformanceFrequency(&f); QueryPerformanceCounter(&a);
    memset(&e, 0, sizeof e);
    if (!HeapLock(heap)) { say("  heap walk (%s): lock failed, error %u", when, (unsigned)GetLastError()); return; }
    while (HeapWalk(heap, &e))
        if (e.wFlags & PROCESS_HEAP_ENTRY_BUSY) { n++; bytes += e.cbData; if (e.cbData > max) max = e.cbData; if (e.cbData >= 0x7F000) big++; }
    err = GetLastError();
    HeapUnlock(heap);
    QueryPerformanceCounter(&b);
    say("  heap walk (%s): %u blocks, %.1f MB, largest %.1f MB, %u over 508 KB, took %.0f ms%s", when, n, bytes / 1048576.0,
        max / 1048576.0, big, (b.QuadPart - a.QuadPart) * 1000.0 / f.QuadPart, err == ERROR_NO_MORE_ITEMS ? "" : " (INCOMPLETE)");
}

/* ---- threads and modules ---- */
typedef LONG (WINAPI *QueryThreadFn)(HANDLE, int, void *, ULONG, ULONG *);
static DWORD g_known[256]; static unsigned g_nknown;

static void log_threads(void)
{
    static QueryThreadFn q;
    DWORD now[256]; unsigned n = 0;
    THREADENTRY32 te = { .dwSize = sizeof te };
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE) return;
    if (!q) q = (QueryThreadFn)(void *)GetProcAddress(GetModuleHandleA("ntdll"), "NtQueryInformationThread");
    if (Thread32First(snap, &te)) do {
        if (te.th32OwnerProcessID != GetCurrentProcessId() || n >= 256) continue;
        now[n++] = te.th32ThreadID;
        unsigned i; for (i = 0; i < g_nknown && g_known[i] != te.th32ThreadID; i++) ;
        if (i < g_nknown) continue;
        void *start = NULL; HMODULE m = NULL; char path[MAX_PATH] = "?", *name = path;
        HANDLE t = OpenThread(THREAD_QUERY_INFORMATION, FALSE, te.th32ThreadID);
        if (t) { if (q) q(t, 9, &start, sizeof start, NULL); CloseHandle(t); }
        if (start && GetModuleHandleExA(6 /* from address, no refcount */, (LPCSTR)start, &m) && m) {
            GetModuleFileNameA(m, path, sizeof path); path[sizeof path - 1] = 0;
            char *s = strrchr(path, '\\'); if (s) name = s + 1;     /* file name only */
        }
        uintptr_t off = (uintptr_t)start - (uintptr_t)m;
        if ((uintptr_t)m == g_base) off += 0x400000u;               /* comparable to the disassembly */
        say("  thread %u new: %s %s%08X%s", (unsigned)te.th32ThreadID, name, (uintptr_t)m == g_base ? "0x" : "+0x", (unsigned)off,
            te.th32ThreadID == GetCurrentThreadId() ? " (this logger)" : "");
    } while (Thread32Next(snap, &te));
    CloseHandle(snap);
    for (unsigned i = 0; i < g_nknown; i++) {
        unsigned k; for (k = 0; k < n && now[k] != g_known[i]; k++) ;
        if (k == n) say("  thread %u ended", (unsigned)g_known[i]);
    }
    memcpy(g_known, now, n * sizeof *now); g_nknown = n;
}
static void log_modules(void)
{
    HMODULE m[256]; DWORD need = 0; char line[1024] = ""; size_t len = 0;
    if (!EnumProcessModules(GetCurrentProcess(), m, sizeof m, &need)) return;
    unsigned n = need / sizeof *m; if (n > 256) n = 256;
    for (unsigned i = 0; i < n; i++) {
        char p[MAX_PATH] = "", *s; GetModuleFileNameA(m[i], p, sizeof p); p[sizeof p - 1] = 0;
        s = strrchr(p, '\\'); s = s ? s + 1 : p;
        if (len + strlen(s) + 2 >= sizeof line || len > 180) { say("  modules:%s", line); len = 0; line[0] = 0; }
        len += (size_t)snprintf(line + len, sizeof line - len, " %s", s);
    }
    if (len) say("  modules:%s", line);
}

/* ---- sound driver: do the offsets known from F1 Challenge and GTR2 make sense here? ---- */
static void log_sound(void)
{
    static uint32_t was[4] = { 1, 1, 1, 1 }; uint32_t now[4] = { 0, 0, 0, 0 };
    uint8_t *d = g_f.sound_driver ? (uint8_t *)(uintptr_t)AT(uint32_t, g_f.sound_driver) : NULL;
    if (!d || !fc_readable(d, 0x50)) return;
    memcpy(&now[0], d, 4); memcpy(&now[1], d + 0x48, 4); memcpy(&now[2], d + 0x4C, 4); memcpy(&now[3], d + 0x18, 4);
    if (!memcmp(now, was, sizeof now)) return;
    memcpy(was, now, sizeof now);
    say("  sound driver %08X: class table 0x%08X, +48 %08X (%s), +4C %u, +18 %08X (%s)", (unsigned)(uintptr_t)d, (unsigned)now[0], (unsigned)now[1],
        fc_readable((void *)(uintptr_t)now[1], 20) ? "readable" : "no", (unsigned)now[2], (unsigned)now[3], fc_readable((void *)(uintptr_t)now[3], 4) ? "readable" : "no");
}

/* ---- the logger thread ---- */
static DWORD WINAPI logger(void *unused)
{
    State s, old; DWORD now, t_report, t_green = 0; int walked = 1, listed = 0, asked = 0; LONG en = 0, ex = 0, be = 0, ee = 0, fr = 0, sc = 0;
    double game_was = 0, real_was = 0;
    (void)unused;
    memset(&old, 0xFF, sizeof old);
    log_threads(); log_memory(); walk_heap("plugin start");
    t_report = GetTickCount();
    while (WaitForSingleObject(g_stop, 10) == WAIT_TIMEOUT) {
        now = GetTickCount(); read_state(&s);
        if (!asked && g_frames) {                    /* who asks us once per frame, and through which object */
            uint32_t fn, obj; unsigned calls; asked = 1;
            int ok = fc_function_of(g_base, g_caller, &fn, &obj, &calls);
            say("first per-frame question: game thread %u, asked from 0x%08X, function 0x%08X, object 0x%08X, %u call(s)%s", (unsigned)g_game_thread,
                (unsigned)g_caller, (unsigned)fn, (unsigned)obj, calls, ok ? "" : " (not clear)");
        }
        if (g_begin != be) { be = g_begin; say("game says: session started"); }
        if (g_end != ee)   { ee = g_end;   say("game says: session ended"); }
        if (g_enter != en) { en = g_enter; say("game says: driving started"); }
        if (g_exit != ex)  { ex = g_exit;  say("game says: driving ended"); }
        if (memcmp(&s, &old, sizeof s)) {
            say("memory: session %d, phase %d, paused %d, multiplayer %d | interface: session %d, phase %d, cars %d, driving %d | game clock %.3f, real clock %.3f, interface clock %.3f",
                (int)s.session, (int)s.phase, (int)s.paused, (int)s.mp, (int)s.sc_session, (int)s.sc_phase, (int)s.cars, (int)s.rt,
                clock_at(g_f.clock_game), clock_at(g_f.clock_real), g_sc.et);
            int phase = s.phase >= 0 ? s.phase : s.sc_phase, was = old.phase >= 0 ? old.phase : old.sc_phase;
            if (s.rt && phase == 5 && !(old.rt == 1 && was == 5)) {
                if (!listed) { listed = 1; log_modules(); }
                t_green = now; walked = 0; log_threads(); log_memory(); walk_heap("driving, green");
            }
            if (s.rt && phase == 8 && was != 8) { log_threads(); log_memory(); walk_heap("session over"); }
            old = s;
        }
        if (!walked && s.rt && now - t_green >= 60000) { walked = 1; walk_heap("60 s later"); }
        if (now - t_report >= 10000) {
            LONG f = g_frames, c = g_scorings; double gc = clock_at(g_f.clock_game), rc = clock_at(g_f.clock_real), sec = (now - t_report) / 1000.0;
            LONG slow = InterlockedExchange(&g_slow, 0), longest = InterlockedExchange(&g_longest_us, 0);
            if (s.rt) {
                say("%.1f frames/s, longest %.1f ms, %d over 25 ms | clocks moved: game %.2f, real %.2f of %.2f s | %d scoring calls | rain %.2f, wet %.2f%s", (f - fr) / sec,
                    longest / 1000.0, (int)slow, gc - game_was, rc - real_was, sec, (int)(c - sc), g_sc.rain, g_sc.wet, g_other_thread ? " | CALLS FROM ANOTHER THREAD" : "");
                if (g_f.nsum) {
                    char line[200]; int k = 0; line[0] = 0;
                    for (unsigned i = 0; i < g_f.nsum && k < 170; i++) k += snprintf(line + k, sizeof line - (size_t)k, " +%X=%.3f", (unsigned)g_f.sum[i], clock_at(g_f.loop_obj + g_f.sum[i]));
                    say("  time sums:%s | interface clock %.3f", line, g_sc.et);
                }
                log_sound(); log_memory(); log_threads();
            }
            fr = f; sc = c; game_was = gc; real_was = rc; t_report = GetTickCount();
        }
    }
    say("logger stopped after %d frames", (int)g_frames);
    return 0;
}

/* ---- the plugin object ---- */
static void start(void)
{
    char path[MAX_PATH], *s; LARGE_INTEGER f, a, b;
    if (g_thread) return;
    if (!g_base) g_base = (uintptr_t)GetModuleHandleA(NULL);
    g_t0 = GetTickCount();
    if (GetModuleFileNameA(g_self, path, sizeof path - 24) && (s = strrchr(path, '\\'))) {
        char prev[MAX_PATH]; strcpy(s + 1, "rewind_log_prev.txt"); strcpy(prev, path); strcpy(s + 1, "rewind_log.txt");
        MoveFileExA(path, prev, MOVEFILE_REPLACE_EXISTING); g_log = fopen(path, "w");
    }
    say("rFactor rewind logger 0.2.0 (reads only), program at 0x%08X", (unsigned)g_base);
    if (!program_ok()) { say("not the Steam program this logger was made for: it stays off"); return; }
    QueryPerformanceFrequency(&f); QueryPerformanceCounter(&a);
    g_all = fc_find(g_base, &g_f, say);
    QueryPerformanceCounter(&b);
    say("search took %.0f ms: %s", (b.QuadPart - a.QuadPart) * 1000.0 / f.QuadPart, g_all ? "ALL FOUND, all checks hold" : "INCOMPLETE");
    say("  game object %08X, session %08X, phase %08X, paused %08X, network %08X +%X, sound %08X driver %08X, heap %08X", (unsigned)g_f.game, (unsigned)g_f.session,
        (unsigned)g_f.phase, (unsigned)g_f.paused, (unsigned)g_f.net, (unsigned)g_f.mp_offset, (unsigned)g_f.sound_mgr, (unsigned)g_f.sound_driver, (unsigned)g_f.heap);
    say("  set pause %08X, sound pause %08X, resume %08X, clocks: game %08X, real %08X, stopwatch %08X", (unsigned)g_f.set_pause, (unsigned)g_f.sound_pause,
        (unsigned)g_f.sound_resume, (unsigned)g_f.clock_game, (unsigned)g_f.clock_real, (unsigned)g_f.stopwatch);
    if (g_f.failed) { memset(&g_f, 0, sizeof g_f); say("a check failed: none of these addresses are used, only the plugin interface"); }
    g_stop = CreateEventA(NULL, TRUE, FALSE, NULL);
    if (g_stop) g_thread = CreateThread(NULL, 0, logger, NULL, 0, NULL);
    say(g_thread ? "logger started" : "could not start the logger thread");
}
static void stop(void)
{
    HMODULE pin;
    if (g_thread) {
        SetEvent(g_stop);
        if (WaitForSingleObject(g_thread, 3000) != WAIT_OBJECT_0) {   /* still busy: keep the code in memory */
            GetModuleHandleExA(5 /* pin, from address */, (LPCSTR)(void *)&stop, &pin); return;
        }
        CloseHandle(g_thread); CloseHandle(g_stop); g_thread = g_stop = NULL;
    }
    if (g_log) { fclose(g_log); g_log = NULL; }
}
#define TC static __attribute__((thiscall))
TC int m0(void *t) { (void)t; return 0; }
TC int m1(void *t, uint32_t a) { (void)t; (void)a; return 0; }
TC int m2(void *t, uint32_t a, uint32_t b) { (void)t; (void)a; (void)b; return 0; }
TC int m_start(void *t) { (void)t; start(); return 0; }
TC int m_stop(void *t)  { (void)t; stop(); return 0; }
TC int m_enter(void *t) { (void)t; InterlockedIncrement(&g_enter); return 0; }
TC int m_exit(void *t)  { (void)t; InterlockedIncrement(&g_exit); return 0; }
TC int m_begin(void *t) { (void)t; InterlockedIncrement(&g_begin); return 0; }
TC int m_end(void *t)   { (void)t; InterlockedIncrement(&g_end); return 0; }
/* "Do you want graphics data?" once per frame. The answer is no; the question is all we need. */
TC int m_frame(void *t)
{
    static LARGE_INTEGER last, freq; LARGE_INTEGER n; DWORD id = GetCurrentThreadId();
    (void)t;
    if (!g_frames) { QueryPerformanceFrequency(&freq); g_game_thread = id; g_caller = (uint32_t)((uintptr_t)__builtin_return_address(0) - g_base + 0x400000u); }
    if (id != g_game_thread) { g_other_thread = 1; return 0; }
    QueryPerformanceCounter(&n);
    if (last.QuadPart) {
        LONGLONG us = (n.QuadPart - last.QuadPart) * 1000000 / freq.QuadPart;
        if (us > 25000) InterlockedIncrement(&g_slow);
        if (us > g_longest_us) g_longest_us = us > 0x7FFFFFFF ? 0x7FFFFFFF : (LONG)us;
    }
    last = n; InterlockedIncrement(&g_frames);
    return 0;
}
TC int m_want_scoring(void *t) { (void)t; return g_thread != NULL; }
TC int m_scoring(void *t, const Scoring *i)
{
    (void)t;
    if (!i) return 0;
    g_sc.session = i->session; g_sc.cars = i->cars; g_sc.max_laps = i->max_laps; g_sc.et = i->et; g_sc.phase = i->phase; g_sc.realtime = i->realtime;
    g_sc.rain = i->rain; g_sc.wet = i->wet_on; InterlockedIncrement(&g_scorings);
    return 0;
}
TC void *m_delete(void *t, int flag) { (void)flag; return t; }                /* static object: nothing to free */
TC int m_info(void *t);

static const void *const g_object_vt[28] = {
    m_delete, m_stop /* Destroy: the game unloads through this one */, m_info, m0 /* property count */, m1, m1,
    m_start, m_stop, m_enter, m_exit, m0 /* wants telemetry */, m1, m_frame /* wants graphics */, m1,
    m0 /* has hardware */, m1, m0, m0, m2 /* CheckHWControl */, m1 /* ForceFeedback */,
    m_want_scoring, m1 /* scoring, version 2 */, m_begin, m_end, m1 /* telemetry V2 */, m1 /* graphics V2 */, m_scoring, m1 /* RequestCommentary */ };
static struct { const void *const *vt; } g_object = { g_object_vt };

TC const char *i_name(void *t) { (void)t; return "RewindLogger"; }
TC const char *i_desc(void *t) { (void)t; return "Logs clock, phase, memory and threads. Changes nothing."; }
TC const char *i_sub(void *t)  { (void)t; return "Internals"; }
TC int i_type(void *t) { (void)t; return 9; }                                 /* as the installed plugins say */
TC int i_version(void *t) { (void)t; return 3; }
TC void *i_object(void *t) { (void)t; return &g_object; }
static const void *const g_info_vt[8] = { m_delete, i_name, i_name, i_desc, i_type, i_sub, i_version, i_object };
static struct { const void *const *vt; } g_info = { g_info_vt };
TC int m_info(void *t) { (void)t; return (int)(uintptr_t)&g_info; }

EXPORT const char *__cdecl GetPluginName(void) { return "RewindLogger"; }
EXPORT unsigned __cdecl GetPluginVersion(void) { return 1; }
EXPORT unsigned __cdecl GetPluginObjectCount(void) { return 1; }
EXPORT void *__cdecl GetPluginObjectInfo(unsigned i) { return i == 0 ? (void *)&g_info : NULL; }
#ifdef RL_TEST
EXPORT void __cdecl TestSetup(uintptr_t base, uint32_t stamp, uint32_t size) { g_base = base; g_stamp = stamp; g_size = size; }
EXPORT Found *__cdecl TestFound(void) { return &g_f; }
EXPORT int __cdecl TestFunctionOf(uintptr_t b, uint32_t a, uint32_t *f, uint32_t *o, unsigned *n) { return fc_function_of(b, a, f, o, n); }
#endif

BOOL WINAPI DllMain(HINSTANCE h, DWORD why, LPVOID r)
{
    (void)r;
    if (why == DLL_PROCESS_ATTACH) { g_self = h; DisableThreadLibraryCalls(h); }
    return TRUE;
}
