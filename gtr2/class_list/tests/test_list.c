/* Maps the real GTR2.exe (its code is not started), gives it a fake menu and a fake Direct3D device, and drives the plugin through
 * the patched places as the game would. Real game code used: list access, "which part of the selector", hit test entry, press, release.
 * test_list <test dll> <GTR2.exe> <GameData folder> <drawing.txt> [part parts], OWN_FILE and OWN_NAME for a class renamed in class_list.ini: 0.4 s per class, so run parts side by side */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#undef THIS
#define THIS __attribute__((thiscall))
typedef struct { const char *name; int nn; const char *file; int fn; const char *t; int tn; } Item;
typedef struct Node { Item *it; struct Node *next; } Node;
static uint8_t *img; static FILE *out; static int fails, used = -1, shown, hints, hits, olddraw, clears, texts;
#define VA(a) (img + (a) - 0x400000u)
#define G(t, a) (*(t *)VA(a))
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); ++fails; } } while (0)
static uint8_t box[0x400], ui[0x400], page[0x100]; static void *dev_vt[60], *dev[1] = { dev_vt };
static uint8_t renderer[0x2600];
static LONG WINAPI f_clear(void *d, DWORD n, const LONG *r, DWORD fl, DWORD c, float z, DWORD s)
{ (void)d; (void)z; (void)s; CHECK(n == 1 && fl == 1); ++clears; if (out) fprintf(out, "R %ld %ld %ld %ld %08lX\n", r[0], r[1], r[2], r[3], c); return 0; }
static THIS int f_text(void *u, const char *f, const char *s, int x, int y, int j, int t)
{ CHECK(u == ui); CHECK((!j && !t) || !strcmp(s, "BPR Bonus")); ++texts; if (out) fprintf(out, "T %d %d %s|%s\n", x, y, f, s); return 1; }
static THIS int f_measure(void *u, const char *f, const char *s, int *w, int *h, int t) { (void)u; (void)f; (void)t; *w = (int)(strlen(s) * 5.3); *h = 12; return 1; }
static THIS void f_size(void *p, int *w, int *h) { (void)p; *w = 1920; *h = 1080; }
static THIS void f_use(void *b, int user) { CHECK(b == box && user == 1); used = *(int *)(box + 0x358); }
static THIS void f_show(void *b) { CHECK(b == box); ++shown; }
static THIS void f_hints(void *u) { CHECK(u == ui); ++hints; }
static THIS void *f_hit(void *u, void **a, void **b) { CHECK(u == ui && !a && !b); ++hits; return page; }
static THIS int f_one(void *b, int a) { (void)b; (void)a; return 0; }
static THIS const char *f_same(void *d, const char *s) { (void)d; return s; }
static THIS int f_none(void *b) { (void)b; return 0; }
static THIS int f_step(void *b, int d) { CHECK(b == box); *(int *)(box + 0x358) += d ? 1 : -1; return 0; }
static THIS int f_corner(void *b, int n) { (void)b; static const int x[] = { 180, 350, 2, 156 }; return *(int *)(box + 0xC) + x[n & 3]; }
static void jump(uint32_t va, void *fn) { DWORD o; uint8_t *p = VA(va); int32_t r = (int32_t)((uint8_t *)fn - p - 5); VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &o); p[0] = 0xE9; memcpy(p + 1, &r, 4); }
static void *target(uint32_t va) { int32_t r; memcpy(&r, VA(va) + 1, 4); return VA(va) + 5 + r; }
#define SLOT(o, T) ((THIS T)(*(void ***)box)[(o) / 4])
/* The game's own draw method runs here. Called as 0x4D8F09 does, with the stack compared: a hook with wrong arguments shows. */
static void draw_box(void)
{
    int q[4] = { -9999, -9999, -9999, -9999 }, *p = q; uintptr_t before, after; void *fn = (*(void ***)box)[0x18 / 4], *self = box; int t = texts;
    __asm__ volatile("movl %%esp,%%esi\n\tleal 12(%%edi),%%eax\n\tpushl %%eax\n\tleal 8(%%edi),%%eax\n\tpushl %%eax\n\tleal 4(%%edi),%%eax\n\tpushl %%eax\n\tpushl %%edi\n\tcall *%%ebx\n\t"
                     "movl %%esp,%%edx\n\tmovl %%esi,%%esp" : "=&S"(before), "=&d"(after), "+c"(self) : "D"(p), "b"(fn) : "eax", "memory", "cc");
    CHECK(before == after); CHECK(q[0] != -9999 && q[1] != -9999 && q[2] != -9999 && q[3] != -9999); CHECK(texts > t); ++olddraw;
}
static void frame(int visible) { if (visible) draw_box(); ((THIS void (*)(void *))target(0x4E6E7C))(ui); }
static void *hit(void) { return ((THIS void *(*)(void *, void *, void *))target(0x4E696A))(ui, NULL, NULL); }
static void mouse(int x, int y) { *(int *)(ui + 0x58) = x; *(int *)(ui + 0x5C) = y; }
static int press(void) { return SLOT(0x84, int (*)(void *))(box); }
static int release(void) { return SLOT(0x88, int (*)(void *))(box); }
static int find(const char *file, const char *want, int *x, int *y)      /* where a name was drawn */
{
    char l[200]; FILE *f = fopen(file, "r"); int r = 0;
    while (f && fgets(l, sizeof l, f)) { char *b = strchr(l, '|'); if (*l == 'T' && b && !strncmp(b + 1, want, strlen(want)) && b[1 + strlen(want)] == '\n') { r = sscanf(l + 1, "%d %d", x, y) == 2; } }
    if (f) fclose(f);
    return r;
}
static LONG WINAPI crashed(EXCEPTION_POINTERS *x)
{
    uint8_t *a = x->ExceptionRecord->ExceptionAddress;
    printf("CRASH %08lX at %p (GTR2.exe 0x%08X), address %08X\n", x->ExceptionRecord->ExceptionCode, (void *)a, (unsigned)(a - img + 0x400000), (unsigned)x->ExceptionRecord->ExceptionInformation[1]);
    fflush(stdout); ExitProcess(3);
}
static void close_it(void) { mouse(400, 590); press(); release(); }
static int (__cdecl *pages)(void);
static int wheel(int down) { return SLOT(down ? 0x68 : 0x64, int (*)(void *))(box); }
static int show(const char *file, const char *want, int *x, int *y)      /* turns pages until the name is drawn */
{
    int p, q = pages(); for (p = 0; p < q; p++) CHECK(wheel(0) == 0);
    for (p = 0; p < q; p++) { mouse(400, 590); out = fopen(file, "w"); frame(1); fclose(out); out = NULL; if (find(file, want, x, y)) return 1; wheel(1); }
    return 0;
}
int main(int c, char **v)
{
    static Item it[1000]; static Node nd[1000]; int n = 0, i, x = 0, y = 0; char pat[1024], before[0xC0], line[512]; WIN32_FIND_DATAA fd; HANDLE h; uint8_t s1[5], s2[5];
    int part = c > 6 ? atoi(v[5]) : 0, parts = c > 6 ? atoi(v[6]) : 1; if (c < 5) return 2;
    SetUnhandledExceptionFilter(crashed);
    img = (uint8_t *)LoadLibraryExA(v[2], NULL, DONT_RESOLVE_DLL_REFERENCES);
    if (!img) { printf("cannot map %s\n", v[2]); return 1; }
    printf("GTR2.exe mapped at %p\n", (void *)img);
    HMODULE m = LoadLibraryA(v[1]); if (!m) return 1;
    ((void (__cdecl *)(uintptr_t))(void *)GetProcAddress(m, "TestSetBase"))((uintptr_t)img);
    pages = (void *)GetProcAddress(m, "TestPages");
    void *info = ((void *(__cdecl *)(unsigned))(void *)GetProcAddress(m, "GetPluginObjectInfo"))(0);
    void *obj = ((THIS void *(*)(void *))(*(void ***)info)[7])(info);
    memcpy(before, VA(0x690584), sizeof before); memcpy(s1, VA(0x4E6E7C), 5); memcpy(s2, VA(0x4E696A), 5);
    ((THIS int (*)(void *))(*(void ***)obj)[6])(obj);
    CHECK(memcmp(before, VA(0x690584), sizeof before) != 0);              /* accepted the real program */
    /* only now replace what needs a running game */
    jump(0x4E6450, f_text); jump(0x4E6390, f_measure); jump(0x4E2880, f_size); jump(0x4A3170, f_use); jump(0x4E4410, f_hints);
    jump(0x4E4BA0, f_hit); jump(0x420040, f_same); jump(0x4D4260, f_corner); jump(0x4B59D0, f_show); jump(0x4A32A0, f_step); jump(0x4D2DF0, f_one); jump(0x4D1CB0, f_none);
    snprintf(pat, sizeof pat, "%s\\SIM_*.gdb", v[3]); h = FindFirstFileA(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) do {
        char *nm = NULL; FILE *f; snprintf(pat, sizeof pat, "%s\\%s", v[3], fd.cFileName);
        if ((f = fopen(pat, "r"))) { while (fgets(line, sizeof line, f)) { char *q = line; while (*q == ' ' || *q == '\t') ++q; if (!_strnicmp(q, "Game Name", 9) && (q = strchr(q, '='))) { q[strcspn(q, "\r\n")] = 0; nm = _strdup(q + 1); break; } } fclose(f); }
        it[n].name = nm; it[n].file = _strdup(fd.cFileName); nd[n].it = &it[n]; if (n) nd[n - 1].next = &nd[n]; ++n;
    } while (n < 1000 && FindNextFileA(h, &fd));
    printf("%d classes\n", n); CHECK(n > 0);
    *(void **)box = VA(0x690584); *(Node **)(box + 0x348) = nd; *(int *)(box + 0x354) = n; *(int *)(box + 0x358) = 5; *(int *)(box + 0x35C) = n - 1; *(void **)(box + 0x30) = ui;
    { static const char *font[16] = { "FT_GARAGE_TEXT" }; *(void **)(ui + 0x170) = font; }
    { static char shown_name[256] = "BPR Bonus"; *(char **)(box + 0x31C) = shown_name; *(int *)(box + 0x324) = 256; }
    *(int *)(box + 0x0C) = -33; *(int *)(box + 0x10) = 348; *(int *)(box + 4) = 165; *(int *)(box + 8) = 202; box[0x65] = 1; box[0x331] = 1;
    { DWORD o; VirtualProtect(VA(0x94E000), 0x1000, PAGE_READWRITE, &o); VirtualProtect(VA(0xF3C000), 0x1000, PAGE_READWRITE, &o); }
    G(void *, 0x94E624) = ui; G(void *, 0xF3C7F4) = renderer; *(void **)(renderer + 0x254C) = dev; dev_vt[43] = (void *)f_clear;
    /* closed: everything as before, plus one hint */
    frame(1); CHECK(olddraw == 1 && hints == 1 && !clears && texts == 2); mouse(400, 400); CHECK(hit() == page);
    /* arrows still step */
    mouse(135, 180); { int a = *(int *)(box + 0x358); press(); release(); CHECK(*(int *)(box + 0x358) == a - 1 && used == -1); }
    mouse(330, 180); { int a = *(int *)(box + 0x358); press(); release(); CHECK(*(int *)(box + 0x358) == a + 1); }
    /* open by clicking the name; the release of that click selects nothing */
    mouse(230, 180); CHECK(press() == 1); frame(1); CHECK(release() == 1 && used == -1); CHECK(hit() == box);
    out = fopen(v[4], "w"); mouse(230, 180); frame(1); fclose(out); out = NULL; CHECK(clears > 4 && (pages() > 1 || texts > n)); printf("%d page(s)\n", pages());
    if (pages() > 1) {                                                    /* the words Next and Previous */
        int a, b; for (i = 0; i < 9; i++) wheel(0);
        CHECK(show(v[4], "Next", &a, &b)); mouse(a + 5, b + 5); press(); release(); CHECK(hit() == box);
        out = fopen(v[4], "w"); frame(1); fclose(out); out = NULL; { char w[32]; snprintf(w, sizeof w, "Page 2 of %d", pages()); CHECK(find(v[4], w, &a, &b)); }
        CHECK(find(v[4], "Previous", &a, &b)); mouse(a + 5, b + 5); press(); release();
        out = fopen(v[4], "w"); frame(1); fclose(out); out = NULL; { char w[32]; snprintf(w, sizeof w, "Page 1 of %d", pages()); CHECK(find(v[4], w, &a, &b)); }
    }
    /* every class: its row, a click on it, the right index used, list closed, then guarded against a double click */
    for (i = part; i < n; i += parts) {
        static char want[128]; const char *q = it[i].name; size_t k; int row = 0, X = 0, Y = 0, found = 0;
        while (*q == ' ' || *q == '\t') ++q;
        snprintf(want, sizeof want, "%.63s", q); for (k = strlen(want); k && want[k - 1] == ' ';) want[--k] = 0;
        used = -1; (void)row;
        if (!strcmp(it[i].file, "SIM_OFFICIAL.gdb")) strcpy(want, "GTR2 - All cars");
        if (!strcmp(it[i].file, "SIM_SingleMakes.gdb")) strcpy(want, "GTR2 - Single makes");
        if (!strcmp(it[i].file, "SIM_Specials.gdb")) strcpy(want, "GTR2 - Specials");
        { const char *o = getenv("OWN_FILE"), *w = getenv("OWN_NAME"); if (o && w && !_stricmp(it[i].file, o)) snprintf(want, sizeof want, "%s", w); }   /* renamed in class_list.ini */
        Sleep(0); if (i != part) { Sleep(410); mouse(230, 180); press(); release(); }
        found = show(v[4], want, &X, &Y); if (!found) { printf("FAIL not drawn: %s\n", want); ++fails; close_it(); continue; }
        frame(1); mouse(X + 5, Y + 5); CHECK(hit() == box); press(); release();
        if (used != i) { printf("FAIL %s: used %d, expected %d\n", want, used, i); ++fails; }
        CHECK(hit() == box); { int s = shown; press(); release(); CHECK(shown == s && used == i); }
    }
    /* outside click, right click, page change */
    Sleep(410); used = -1; mouse(230, 180); press(); release(); mouse(400, 590); press(); release(); CHECK(used == -1); Sleep(410); CHECK(hit() == page);
    mouse(230, 180); press(); release(); CHECK(hit() == box); SLOT(0x4C, int (*)(void *))(box); Sleep(410); CHECK(hit() == page);
    press(); release(); frame(1); frame(0); i = hints; frame(0); CHECK(hints == i + 1); CHECK(hit() == page);
    ((THIS int (*)(void *))(*(void ***)obj)[7])(obj);
    CHECK(!memcmp(before, VA(0x690584), sizeof before) && !memcmp(s1, VA(0x4E6E7C), 5) && !memcmp(s2, VA(0x4E696A), 5));
    printf("%s (%d failures)\n", fails ? "FAILED" : "all checks passed", fails); (void)x; (void)y;
    return fails != 0;
}
