/* GTR2 class list: shows every class (GameData\SIM_*.gdb) at once on the car class page.
 *
 * For the readable GTR2.exe (Steam / "Digital"), loaded by its own plugin loader. GPL-3.0, see repository licence.
 * The arrows of the class selector (Options_SpinboxGDB) change an index and call two functions. This plugin sets the
 * same index from a list and calls the same two functions, on the game thread, inside the game's own mouse event.
 * Addresses: README.md. */
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "class_shared.h"

#define VERSION "0.2.0"
#define EXPORT __declspec(dllexport)
#define THIS __attribute__((thiscall))
#define HOOK __attribute__((thiscall, force_align_arg_pointer))

static uintptr_t g_base;
#define VA(va) (g_base + ((va) - 0x400000u))
#define AT(type, va) (*(type volatile *)VA(va))
#define FIELD(o, off, type) (*(type *)((uint8_t *)(o) + (off)))
#define UI   AT(void *, 0x94E624)             /* menu manager: +0x58, +0x5C mouse in 800 x 600 units, +0x170 font in use */
#define PAPER ((void *)VA(0x94E830))

static HMODULE g_self;
static char g_ini[MAX_PATH];                  /* Plugins\class_list.ini, written by the setup tool; may be missing */
static FILE *g_log;
static int g_on;

static void say(const char *fmt, ...)
{
    va_list ap;
    if (!g_log) return;
    va_start(ap, fmt); vfprintf(g_log, fmt, ap); va_end(ap);
    fputc('\n', g_log); fflush(g_log);
}

static int readable(uintptr_t a, size_t n)
{
    MEMORY_BASIC_INFORMATION mi;
    return a && VirtualQuery((void *)a, &mi, sizeof mi) && mi.State == MEM_COMMIT && !(mi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) &&
           a + n <= (uintptr_t)mi.BaseAddress + mi.RegionSize;
}
static uint32_t program_differs(void)
{
    size_t i;
    for (i = 0; i < sizeof g_sigs / sizeof *g_sigs; i++)
        if (!readable(VA(g_sigs[i].va), g_sigs[i].n) || memcmp((void *)VA(g_sigs[i].va), g_sigs[i].b, g_sigs[i].n)) return g_sigs[i].va;
    for (i = 0; i < sizeof g_slots / sizeof *g_slots; i++)
        if (!readable(VA(VT + g_slots[i].slot), 4) || AT(uint32_t, VT + g_slots[i].slot) != VA(g_slots[i].va)) return VT + g_slots[i].slot;
    return 0;
}

/* ---- the game's own functions ---- */
typedef struct { const char *name; int32_t name_n; const char *file; int32_t file_n; const char *title; int32_t title_n; } Item;
static int   list_count(void *box)        { return ((THIS int (*)(void *))VA(0x60D710))((uint8_t *)box + 0x348); }
static Item *list_item(void *box, int n)  { return ((THIS Item *(*)(void *, int))VA(0x4075E0))((uint8_t *)box + 0x348, n); }
static void  text(const char *font, const char *s, int x, int y)
{
    ((THIS int (*)(void *, const char *, const char *, int, int, int, int))VA(0x4E6450))(UI, font, s, x, y, 0, 0);
}
static int text_width(const char *font, const char *s)
{
    int w = 0, h = 0;
    ((THIS int (*)(void *, const char *, const char *, int *, int *, int))VA(0x4E6390))(UI, font, s, &w, &h, 0);
    return w;
}

/* ---- the list: groups by file name, then by name ---- */
#define MAXN 1024
typedef struct { int index, group; char name[64]; } Row;                  /* index -1: heading, -2: empty line */
static Row g_row[MAXN], g_line[MAXN + 3 * MAXG];
static int g_rows, g_lines, g_per, g_h, g_page, g_pages;                  /* lines, lines per column, line height */
enum { COLS = 4, X0 = 12, Y0 = 62, WIDE = 194, X1 = 788, Y1 = 560, TOP = 24, LOW = 11 /* least line height */, MOST = (Y1 - Y0 - TOP - 6) / LOW, PREV = 560, NEXT = 700 };

static int by_group_name(const void *a, const void *b)
{
    const Row *p = a, *q = b; int c;
    if (p->group != q->group) return p->group - q->group;
    c = lstrcmpiA(p->name, q->name);
    return c ? c : p->index - q->index;
}
static void fit(char *s)                                                  /* cut what does not fit the column */
{
    size_t n = strlen(s);
    if (text_width("FT_GARAGE_TEXT", s) <= WIDE - 10) return;
    while (n > 3) { s[--n] = 0; s[n - 1] = s[n - 2] = '.'; if (text_width("FT_GARAGE_TEXT", s) <= WIDE - 10) return; }
}
static void build(void *box)
{
    int i, n = list_count(box), group = -1; size_t k; Entry *e;
    g_rows = g_lines = 0; g_groups = GROUPS;
    read_ini(g_ini, NULL, 0);                                             /* every time, so that changes show without a restart */
    for (i = 0; i < n && g_rows < MAXN; i++) {
        Item *it = list_item(box, i); Row *r = &g_row[g_rows]; const char *file, *name, *own;
        if (!it) break;
        file = it->file ? it->file : ""; name = it->name && *it->name ? it->name : file;
        e = entry_of(file);
        r->index = i; r->group = e && *e->group ? group_of(e->group) : guess_group(file, name);
        if (e && *e->name) name = e->name; else if ((own = clearer_name(file))) name = own;
        while (*name == ' ' || *name == '\t') ++name;
        snprintf(r->name, sizeof r->name, "%s", name);
        for (k = strlen(r->name); k && (r->name[k - 1] == ' ' || r->name[k - 1] == '\t'); ) r->name[--k] = 0;
        fit(r->name);
        ++g_rows;
    }
    qsort(g_row, (size_t)g_rows, sizeof *g_row, by_group_name);
    for (n = i = 0; i < g_rows; i++) if (!i || g_row[i].group != g_row[i - 1].group) n += 2;
    g_per = (g_rows + n + COLS - 1) / COLS; if (g_per > MOST) g_per = MOST; if (g_per < 2) g_per = 2;
again:
    for (g_lines = 0, group = -1, i = 0; i < g_rows; i++) {
        if (g_row[i].group != group) {
            group = g_row[i].group;
            if (g_lines % g_per) { g_line[g_lines].index = -2; g_line[g_lines++].name[0] = 0; }
            if (g_lines % g_per == g_per - 1) { g_line[g_lines].index = -2; g_line[g_lines++].name[0] = 0; }   /* no heading as last line */
            g_line[g_lines].index = -1; snprintf(g_line[g_lines++].name, sizeof g_line->name, "%s", g_title[group]);
        }
        g_line[g_lines++] = g_row[i];
    }
    if (g_lines > g_per * COLS && g_per < MOST) { ++g_per; goto again; }
    g_pages = (g_lines + g_per * COLS - 1) / (g_per * COLS);
    g_h = (Y1 - Y0 - TOP - 6) / g_per; if (g_h > 14) g_h = 14;
    for (g_page = i = 0; i < g_lines; i++) if (g_line[i].index == FIELD(box, 0x358, int)) g_page = i / (g_per * COLS);  /* where the class in use is */
}

/* ---- state ---- */
static void *g_box;                           /* the selector that was drawn last */
static int g_open, g_seen, g_pressed = -1;
static DWORD g_quiet;                         /* after closing: the second half of a double click must not reach the page */
static int quiet(void) { return g_quiet && (int32_t)(GetTickCount() - g_quiet) < 0; }
static void close_list(void) { g_open = 0; g_pressed = -1; g_quiet = (GetTickCount() + 400) | 1; }

static int line_at(int x, int y)              /* a line with a class, or -1 */
{
    int c = (x - X0 - 4) / WIDE, l = g_h ? (y - Y0 - TOP) / g_h : -1, i;
    if (x < X0 + 4 || y < Y0 + TOP || c >= COLS || l < 0 || l >= g_per) return -1;
    i = g_page * g_per * COLS + c * g_per + l;
    return i < g_lines && g_line[i].index >= 0 ? i : -1;
}
static int mouse_line(void) { void *ui = UI; return ui ? line_at(FIELD(ui, 0x58, int), FIELD(ui, 0x5C, int)) : -1; }
static int inside(void) { void *ui = UI; int x = FIELD(ui, 0x58, int), y = FIELD(ui, 0x5C, int); return x >= X0 && x < X1 && y >= Y0 && y < Y1; }

static void turn(int by) { int p = g_page + by; if (p >= 0 && p < g_pages) { g_page = p; g_pressed = -1; } }
static int turn_at(void)                      /* mouse on "previous" or "next": -1, 1 */
{
    void *ui = UI; int x = FIELD(ui, 0x58, int), y = FIELD(ui, 0x5C, int);
    if (g_pages < 2 || y < Y0 || y >= Y0 + 18) return 0;
    return x >= PREV && x < PREV + 60 ? -1 : x >= NEXT && x < NEXT + 60 ? 1 : 0;
}

static void choose(void *box, int index)      /* what an arrow does (0x4A32A0), with any index */
{
    Item *it;
    if (index < 0 || index >= list_count(box) || !(it = list_item(box, index))) return;
    say("class %d: %s (%s)", index, it->name ? it->name : "", it->file ? it->file : "");
    FIELD(box, 0x358, int) = index;
    ((THIS void (*)(void *, int))VA(0x4A3170))(box, 1);
    ((THIS void (*)(void *))(*(void ***)box)[0xB8 / 4])(box);
}

/* ---- drawing ---- */
static void fill(int x0, int y0, int x1, int y1, uint32_t color)          /* 800 x 600 units */
{
    uintptr_t r = AT(uintptr_t, 0xF3C7F4); void *d; int w = 0, h = 0;
    struct { LONG x1, y1, x2, y2; } q;
    if (!r || !(d = *(void **)(r + 0x254C))) return;
    ((THIS void (*)(void *, int *, int *))VA(0x4E2880))(PAPER, &w, &h);
    q.x1 = x0 * w / 800; q.x2 = x1 * w / 800; q.y1 = y0 * h / 600; q.y2 = y1 * h / 600;
    ((LONG (WINAPI *)(void *, DWORD, const void *, DWORD, DWORD, float, DWORD))(*(void ***)d)[43])(d, 1, &q, 1 /* colour only */, color, 1.0f, 0);
}
static void draw_list(void)
{
    int i, hot = mouse_line(), now = FIELD(g_box, 0x358, int); char t[96];
    fill(X0 - 1, Y0 - 1, X1 + 1, Y1 + 1, 0xFF6E7378); fill(X0, Y0, X1, Y1, 0xFF14171B); fill(X0, Y0, X1, Y0 + 18, 0xFF2A3037);
    snprintf(t, sizeof t, "ALL CLASSES (%d)", g_rows);
    text("FT_GARAGE_TEXT", t, X0 + 6, Y0 + 3);
    text("FT_GARAGE_DISABLED", "Click a class to select it. Click outside to close.", X0 + 200, Y0 + 3);
    if (g_pages > 1) {
        snprintf(t, sizeof t, "Page %d of %d", g_page + 1, g_pages);
        text(g_page ? "FT_GARAGE_TEXT2" : "FT_GARAGE_DISABLED", "Previous", PREV + 4, Y0 + 3); text("FT_GARAGE_TEXT", t, PREV + 66, Y0 + 3);
        text(g_page < g_pages - 1 ? "FT_GARAGE_TEXT2" : "FT_GARAGE_DISABLED", "Next", NEXT + 4, Y0 + 3);
    }
    for (i = g_page * g_per * COLS; i < g_lines && i < (g_page + 1) * g_per * COLS; i++) {
        int l = i - g_page * g_per * COLS, x = X0 + 4 + l / g_per * WIDE, y = Y0 + TOP + l % g_per * g_h;
        if (g_line[i].index == -2) continue;
        if (g_line[i].index == now) fill(x, y, x + WIDE - 6, y + g_h, 0xFF24452E);
        if (i == hot) fill(x, y, x + WIDE - 6, y + g_h, 0xFF3D4854);
        text(g_line[i].index < 0 ? "FT_GARAGE_TEXT2" : g_line[i].index == now ? "FT_LISTBOX_BLUE_SMALL" : "FT_GARAGE_TEXT", g_line[i].name, x + 2, y);
    }
}

/* ---- hooks: two calls in the menu manager ---- */
static HOOK void h_hints(void *ui)            /* last thing drawn on a page */
{
    if (!g_seen) { g_open = 0; g_box = NULL; }                            /* another page is up */
    g_seen = 0;
    if (g_open && g_box) draw_list();
    else ((THIS void (*)(void *))VA(0x4E4410))(ui);
}
static HOOK void *h_hit(void *ui, void **a, void **b)                     /* while the list is open every click is ours */
{
    if (g_box && (g_open || quiet())) return g_box;
    return ((THIS void *(*)(void *, void **, void **))VA(0x4E4BA0))(ui, a, b);
}

/* ---- hooks: methods of the class selector ---- */
#define OLD(va, T) ((THIS T)VA(va))
static HOOK void *h_delete(void *t, int flag) { if (t == g_box) { g_open = 0; g_box = NULL; } return OLD(0x4D1890, void *(*)(void *, int))(t, flag); }
static HOOK int h_load(void *t) { if (t == g_box) g_open = 0; return OLD(0x4D1720, int (*)(void *))(t); }        /* reads the files again */
static HOOK int h_draw(void *t, int *a, int *b, int *c, int *d)             /* the four say where it has drawn */
{
    int r = OLD(0x4DDF90, int (*)(void *, int *, int *, int *, int *))(t, a, b, c, d);
    if (g_open && t != g_box) g_open = 0;
    g_box = t; g_seen = 1;
    if (!g_open) text("FT_GARAGE_DISABLED", "Click the class name to see all classes", FIELD(t, 0x0C, int) + 392, FIELD(t, 0x04, int) + 12);
    return r;
}
static HOOK int h_press(void *t)
{
    if (g_open && t == g_box && turn_at()) { turn(turn_at()); return 1; }
    if (g_open && t == g_box) { g_pressed = inside() ? mouse_line() : -2; return 1; }
    if (quiet()) return 1;
    if (t == g_box && !FIELD(t, 0x64, uint8_t) && OLD(0x4D5E20, int (*)(void *))(t) == 2) {      /* not an arrow */
        build(t);
        if (g_rows) { g_open = 1; g_pressed = -1; return 1; }
    }
    return OLD(0x4D3030, int (*)(void *))(t);
}
static HOOK int h_release(void *t)
{
    if (g_open && t == g_box) {
        int l = mouse_line(), p = g_pressed;
        g_pressed = -1;
        if (p == -2) close_list();
        else if (p >= 0 && p == l) { int n = g_line[l].index; close_list(); choose(t, n); }
        return 1;
    }
    return OLD(0x4D30B0, int (*)(void *))(t);
}
static HOOK int h_held(void *t) { return g_open && t == g_box ? 1 : OLD(0x4D2F40, int (*)(void *))(t); }
static HOOK int h_right(void *t) { if (g_open && t == g_box) { close_list(); return 1; } return OLD(0x5C5BC0, int (*)(void *))(t); }

static HOOK int h_wheel_up(void *t)   { if (g_open && t == g_box) turn(-1); return OLD(0x4BF970, int (*)(void *))(t); }
static HOOK int h_wheel_down(void *t) { if (g_open && t == g_box) turn(1); return OLD(0x4BF970, int (*)(void *))(t); }

/* ---- start and stop ---- */
static int write4(uint32_t va, uint32_t v)
{
    DWORD old; void *p = (void *)VA(va);
    if (!VirtualProtect(p, 4, PAGE_EXECUTE_READWRITE, &old)) return 0;
    memcpy(p, &v, 4);
    VirtualProtect(p, 4, old, &old); FlushInstructionCache(GetCurrentProcess(), p, 4);
    return 1;
}
static const struct { int call; uint32_t va; void *fn; uint32_t old; } g_hooks[] = {
    { 0, VT + 0x00, h_delete, 0x4D1890 }, { 0, VT + 0x5C, h_load, 0x4D1720 }, { 0, VT + 0x18, h_draw, 0x4DDF90 }, { 0, VT + 0x4C, h_right, 0x5C5BC0 },
    { 0, VT + 0x84, h_press, 0x4D3030 }, { 0, VT + 0x88, h_release, 0x4D30B0 }, { 0, VT + 0x8C, h_held, 0x4D2F40 },
    { 0, VT + 0x64, h_wheel_up, 0x4BF970 }, { 0, VT + 0x68, h_wheel_down, 0x4BF970 },
    { 1, 0x4E6E7C, h_hints, 0x4E4410 }, { 1, 0x4E696A, h_hit, 0x4E4BA0 } };
static int hooks(int on)
{
    size_t i; int ok = 1;
    for (i = 0; i < sizeof g_hooks / sizeof *g_hooks; i++) {
        uint32_t to = on ? (uint32_t)(uintptr_t)g_hooks[i].fn : (uint32_t)VA(g_hooks[i].old);
        ok &= g_hooks[i].call ? write4(g_hooks[i].va + 1, to - (uint32_t)VA(g_hooks[i].va) - 5) : write4(g_hooks[i].va, to);
    }
    return ok;
}
static void start(void)
{
    char path[MAX_PATH], *s; uint32_t bad;
    if (g_on) return;
    if (!g_base) g_base = (uintptr_t)GetModuleHandleA(NULL);
    if (!g_log && GetModuleFileNameA(g_self, path, sizeof path - 24) && (s = strrchr(path, '\\'))) {
        strcpy(s + 1, "class_list.ini"); strcpy(g_ini, path); strcpy(s + 1, "class_list_log.txt"); g_log = fopen(path, "w");
    }
    say("GTR2 class list " VERSION);
    if ((bad = program_differs())) { say("not the expected GTR2.exe (0x%08X differs): switched off", (unsigned)bad); return; }
    if (!hooks(1)) { hooks(0); say("could not hook: switched off"); return; }
    g_on = 1; say("ready");
}
static void stop(void) { if (g_on) { g_on = 0; g_open = 0; hooks(0); say("stopped"); } }

/* ---- objects the loader expects, as in ../race_rewind ---- */
static THIS int m_zero(void *t)  { (void)t; return 0; }
static THIS int m_start(void *t) { (void)t; start(); return 0; }
static THIS int m_stop(void *t)  { (void)t; stop(); return 0; }
static THIS void *m_delete(void *t, int flag) { (void)flag; return t; }
static const void *const g_object_vt[] = { m_delete, m_zero, m_zero, m_zero, m_zero, m_zero, m_start, m_stop, m_zero, m_zero,
    m_zero, m_zero, m_zero, m_zero, m_zero, m_zero, m_zero, m_zero, m_zero, m_zero, m_zero, m_zero, m_zero, m_zero, m_zero, m_zero, m_zero, m_zero };
static struct { const void *const *vt; } g_object = { g_object_vt };
static THIS const char *i_name(void *t) { (void)t; return "ClassList"; }
static THIS const char *i_desc(void *t) { (void)t; return "Shows all car classes in one list."; }
static THIS const char *i_sub(void *t)  { (void)t; return "Internals"; }
static THIS int i_one(void *t) { (void)t; return 1; }
static THIS void *i_object(void *t) { (void)t; return &g_object; }
static const void *const g_info_vt[] = { m_delete, i_name, i_name, i_desc, i_one, i_sub, i_one, i_object, m_zero, m_zero };
static struct { const void *const *vt; } g_info = { g_info_vt };
EXPORT const char *__cdecl GetPluginName(void) { return "ClassList"; }
EXPORT unsigned __cdecl GetPluginVersion(void) { return 3; }
EXPORT void *__cdecl GetPluginObjectInfo(unsigned i) { return i == 0 ? (void *)&g_info : NULL; }
#ifdef CL_TEST
EXPORT void __cdecl TestSetBase(uintptr_t b) { g_base = b; }
EXPORT int __cdecl TestPages(void) { return g_pages; }
#endif
BOOL WINAPI DllMain(HINSTANCE h, DWORD why, LPVOID r)
{
    (void)r;
    if (why == DLL_PROCESS_ATTACH) { g_self = h; DisableThreadLibraryCalls(h); }
    return TRUE;
}
