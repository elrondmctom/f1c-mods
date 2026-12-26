/* GTR2 rewind, step 1: logging only. Reads game state, changes nothing.
 * For the readable GTR2.exe (Steam / "Digital"). GPL-3.0, see repository licence.
 * Loader contract read from GTR2.exe 0x51CE60 (load) and 0x51CBF0 (unload). */
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <tlhelp32.h>
#include <psapi.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define EXPORT __declspec(dllexport)
#define PREFERRED 0x400000u

static uintptr_t g_base;            /* where GTR2.exe is loaded (ASLR) */
static HMODULE   g_self;
static HANDLE    g_thread, g_stop;
static FILE     *g_log;
static DWORD     g_t0;
static volatile LONG g_enter, g_exit;

#define AT(type, va) (*(volatile type *)(g_base + ((va) - PREFERRED)))

/* ---- log ---- */
static void say(const char *fmt, ...)
{
    va_list ap;
    if (!g_log) return;
    fprintf(g_log, "%9.3f  ", (GetTickCount() - g_t0) / 1000.0);
    va_start(ap, fmt); vfprintf(g_log, fmt, ap); va_end(ap);
    fputc('\n', g_log); fflush(g_log);
}

/* ---- only run against the program the addresses were read from ---- */
typedef struct { uint32_t va; uint8_t n, b[10]; } Sig;
static const Sig g_sigs[] = {
    { 0x432900, 10, {0x53,0x8B,0x5C,0x24,0x08,0x56,0x8B,0xF1,0x8B,0x0D} }, /* set pause    */
    { 0x432937, 8,  {0x88,0x5E,0x7C,0x5E,0x5B,0xC2,0x04,0x00} },           /* pause byte   */
    { 0x433CC0, 10, {0x8B,0x44,0x24,0x04,0x83,0xEC,0x38,0x57,0x8B,0xF9} }, /* set phase    */
    { 0x433705, 5,  {0xE8,0xF6,0x99,0x16,0x00} },                          /* main loop    */
    { 0x59F632, 5,  {0xE8,0x09,0x1F,0x03,0x00} },                          /* clock update */
};
static int program_ok(void)
{
    MEMORY_BASIC_INFORMATION mi;
    for (size_t i = 0; i < sizeof g_sigs / sizeof *g_sigs; i++) {
        const uint8_t *p = (const uint8_t *)(g_base + (g_sigs[i].va - PREFERRED));
        if (!VirtualQuery(p, &mi, sizeof mi) || mi.State != MEM_COMMIT ||
            (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) || memcmp(p, g_sigs[i].b, g_sigs[i].n)) return 0;
    }
    return 1;
}

/* ---- game state ---- */
typedef struct { int32_t state, session, phase, paused, recorder, mp; } State;
static int32_t mp_mode(void)       /* 0 = offline */
{
    uintptr_t o = AT(uintptr_t, 0x94D118);
    MEMORY_BASIC_INFORMATION mi;
    if (!o || !VirtualQuery((void *)(o + 0x1BAB4), &mi, sizeof mi) || mi.State != MEM_COMMIT ||
        (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return -1;
    return *(volatile int32_t *)(o + 0x1BAB4);
}
static void read_state(State *s)
{
    s->state = AT(int32_t, 0x944608);  s->session = AT(int32_t, 0x944610);
    s->phase = AT(int32_t, 0x94467C);  s->paused = AT(uint8_t, 0x944684);
    s->recorder = AT(int32_t, 0xB697CC); s->mp = mp_mode();
}

/* ---- memory ---- */
typedef struct { DWORD cb; SIZE_T allocated, committed, reserved, max_reserve; } HeapSum;
typedef BOOL (WINAPI *HeapSummaryFn)(HANDLE, DWORD, HeapSum *);

static void log_memory(void)
{
    static HeapSummaryFn summary; static int looked;
    MEMORY_BASIC_INFORMATION mi; uint8_t *p = NULL;
    SIZE_T priv = 0, image = 0, mapped = 0, free_total = 0, free_max = 0;
    HANDLE heap = AT(HANDLE, 0xF4125C);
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
    HANDLE heap = AT(HANDLE, 0xF4125C);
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
        if ((uintptr_t)m == g_base) off += PREFERRED;               /* comparable to the disassembly */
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

/* ---- the logger thread ---- */
static DWORD WINAPI logger(void *unused)
{
    State s, old; int32_t frame, last_frame; DWORD now, t_frame, t_report, t_green = 0; int walked = 0, racing_seen = 0;
    unsigned stall = 0; int32_t report_frame; LONG en = 0, ex = 0;
    (void)unused;
    memset(&old, 0xFF, sizeof old);
    last_frame = report_frame = AT(int32_t, 0xF3A440);
    t_frame = t_report = GetTickCount();
    while (WaitForSingleObject(g_stop, 10) == WAIT_TIMEOUT) {
        now = GetTickCount();
        read_state(&s); frame = AT(int32_t, 0xF3A440);
        if (g_enter != en) { en = g_enter; say("game says: driving started"); }
        if (g_exit != ex)  { ex = g_exit;  say("game says: driving ended"); }
        if (memcmp(&s, &old, sizeof s)) {
            say("state %d, session %d, phase %d, paused %d, recorder %d, multiplayer %d | clock %.3f, frame %d", (int)s.state, (int)s.session,
                (int)s.phase, (int)s.paused, (int)s.recorder, (int)s.mp, AT(double, 0xF3A458), (int)frame);
            if (s.state == 5 && s.session == 6 && s.phase == 5 && !(old.state == 5 && old.session == 6 && old.phase == 5)) {
                if (!racing_seen) { racing_seen = 1; log_modules(); }
                t_green = now; walked = 0;
                log_threads(); log_memory(); walk_heap("green");
            }
            if (s.state == 5 && s.session == 6 && s.phase == 8 && old.phase != 8) { log_threads(); log_memory(); walk_heap("race over"); }
            old = s; now = t_frame = GetTickCount(); last_frame = AT(int32_t, 0xF3A440);
        }
        if (s.state == 5 && s.session == 6 && s.phase == 5 && !walked && now - t_green >= 60000) {
            walked = 1; walk_heap("60 s after green"); now = t_frame = GetTickCount(); last_frame = AT(int32_t, 0xF3A440);
        }
        if (frame != last_frame) { last_frame = frame; t_frame = now; }
        else if (now - t_frame > stall) stall = now - t_frame;
        if (now - t_report >= 10000) {
            frame = AT(int32_t, 0xF3A440);
            if (s.state == 5) {
                say("clock %.3f, always-running clock %.3f, %.1f frames/s, longest frame about %u ms", AT(double, 0xF3A458), AT(double, 0xF3A460),
                    (frame - report_frame) * 1000.0 / (now - t_report), stall);
                log_memory(); log_threads();
            }
            report_frame = AT(int32_t, 0xF3A440); t_report = t_frame = GetTickCount(); last_frame = report_frame; stall = 0;
        }
    }
    say("logger stopped");
    return 0;
}

/* ---- objects the game's plugin loader expects ---- */
static void start(void)
{
    char path[MAX_PATH], *s;
    if (g_thread) return;
    if (!g_base) g_base = (uintptr_t)GetModuleHandleA(NULL);
    g_t0 = GetTickCount();
    if (GetModuleFileNameA(g_self, path, sizeof path - 20) && (s = strrchr(path, '\\'))) { strcpy(s + 1, "rewind_log.txt"); g_log = fopen(path, "w"); }
    say("GTR2 rewind logger 0.1.0 (reads only), program loaded at 0x%08X", (unsigned)g_base);
    if (!program_ok()) { say("not the expected GTR2.exe: logger stays off"); return; }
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
typedef __attribute__((thiscall)) int (*Method)(void *);
static __attribute__((thiscall)) int m_zero(void *t)  { (void)t; return 0; }
static __attribute__((thiscall)) int m_start(void *t) { (void)t; start(); return 0; }
static __attribute__((thiscall)) int m_stop(void *t)  { (void)t; stop(); return 0; }
static __attribute__((thiscall)) int m_enter(void *t) { (void)t; InterlockedIncrement(&g_enter); return 0; }
static __attribute__((thiscall)) int m_exit(void *t)  { (void)t; InterlockedIncrement(&g_exit); return 0; }
static __attribute__((thiscall)) void *m_delete(void *t, int flag) { (void)flag; return t; }   /* static object: nothing to free */

/* Plugin object: +0x18 startup, +0x1C shutdown, +0x20/+0x24 driving started/ended, +0x28/+0x30 "want data?" -> no */
static const void *const g_object_vt[] = { m_delete, m_zero, m_zero, m_zero, m_zero, m_zero, m_start, m_stop, m_enter, m_exit,
    m_zero, m_zero, m_zero, m_zero, m_zero, m_zero, m_zero, m_zero, m_zero, m_zero, m_zero, m_zero, m_zero, m_zero, m_zero, m_zero, m_zero, m_zero };
static struct { const void *const *vt; } g_object = { g_object_vt };

static __attribute__((thiscall)) const char *i_name(void *t) { (void)t; return "RewindLogger"; }
static __attribute__((thiscall)) const char *i_desc(void *t) { (void)t; return "Logs clock, phase, memory and threads. Changes nothing."; }
static __attribute__((thiscall)) const char *i_sub(void *t)  { (void)t; return "Internals"; }
static __attribute__((thiscall)) int i_one(void *t) { (void)t; return 1; }                     /* version 1: basic interface only */
static __attribute__((thiscall)) void *i_object(void *t) { (void)t; return &g_object; }
static const void *const g_info_vt[] = { m_delete, i_name, i_name, i_desc, i_one, i_sub, i_one, i_object, m_zero, m_zero };
static struct { const void *const *vt; } g_info = { g_info_vt };

EXPORT const char *__cdecl GetPluginName(void) { return "RewindLogger"; }
EXPORT unsigned __cdecl GetPluginVersion(void) { return 1; }
EXPORT void *__cdecl GetPluginObjectInfo(unsigned i) { return i == 0 ? (void *)&g_info : NULL; }
#ifdef RL_TEST
EXPORT void __cdecl TestSetBase(uintptr_t b) { g_base = b; }
#endif

BOOL WINAPI DllMain(HINSTANCE h, DWORD why, LPVOID r)
{
    (void)r;
    if (why == DLL_PROCESS_ATTACH) { g_self = h; DisableThreadLibraryCalls(h); }
    return TRUE;
}
