/* See find_code.h. Addresses are absolute; rFactor is always loaded at 0x400000 (no ASLR).
 * Pattern language: hex byte; ? any byte; A-Z four bytes, the same everywhere in the pattern;
 * a-z a relative call or jump target, turned into an address. A letter given in *in* must match. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>
#include "find_code.h"

typedef struct { uint8_t *p; uint32_t n, code; } Sec;
static Sec g_sec[16]; static unsigned g_nsec;
static intptr_t g_shift;                             /* real address minus address in the program (tests only) */

int fc_readable(const void *p, uint32_t n)
{
    MEMORY_BASIC_INFORMATION mi; const uint8_t *q = p, *e = q + n;
    if (e < q) return 0;
    while (q < e) {
        if (!VirtualQuery(q, &mi, sizeof mi) || mi.State != MEM_COMMIT || (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return 0;
        q = (const uint8_t *)mi.BaseAddress + mi.RegionSize;
    }
    return 1;
}
static int sections(uintptr_t base)
{
    const IMAGE_DOS_HEADER *d = (void *)base; const IMAGE_NT_HEADERS32 *nt; const IMAGE_SECTION_HEADER *s;
    g_nsec = 0;
    if (!fc_readable(d, 0x1000) || d->e_magic != IMAGE_DOS_SIGNATURE || d->e_lfanew > 0x800) return 0;
    nt = (void *)(base + d->e_lfanew); s = IMAGE_FIRST_SECTION(nt);
    g_shift = (intptr_t)(base - 0x400000);
    for (unsigned i = 0; i < nt->FileHeader.NumberOfSections && g_nsec < 16; i++) {
        Sec c = { (uint8_t *)base + s[i].VirtualAddress, s[i].Misc.VirtualSize, !!(s[i].Characteristics & IMAGE_SCN_CNT_CODE) };
        if (memcmp(s[i].Name, ".text", 6) && memcmp(s[i].Name, ".rdata", 7) && memcmp(s[i].Name, ".data", 6)) continue;
        if (fc_readable(c.p, c.n)) g_sec[g_nsec++] = c;
    }
    return g_nsec == 3;
}
#define REAL(a)  ((uint8_t *)((uintptr_t)(a) + g_shift))
#define PROG(p)  ((uint32_t)((uintptr_t)(p) - g_shift))
static int in_code(uint32_t a) { return a >= PROG(g_sec[0].p) && a < PROG(g_sec[0].p) + g_sec[0].n; }
static int in_data(uint32_t a, uint32_t n) { return a >= PROG(g_sec[2].p) && a + n <= PROG(g_sec[2].p) + g_sec[2].n && a + n > a; }

/* a text including its end, as a string of its own (the compiler puts texts at multiples of 4) */
static uint32_t text(const char *t, unsigned *hits)
{
    size_t n = strlen(t) + 1; uint32_t at = 0; *hits = 0;
    for (unsigned i = 1; i < g_nsec; i++)
        for (uint8_t *p = g_sec[i].p + 1, *e = g_sec[i].p + g_sec[i].n - n; p < e; p++)
            if (*p == (uint8_t)*t && (!p[-1] || !(PROG(p) & 3)) && !memcmp(p, t, n)) { if (!(*hits)++) at = PROG(p); }
    return at;
}

typedef struct { uint32_t cap[26], rel[26]; uint32_t has, hasrel; } Vars;
static int hexv(char c) { return c <= '9' ? c - '0' : c - 'A' + 10; }
/* tokens are separated by blanks; one letter alone is a variable, two characters are a byte */
static int match(const uint8_t *p, const uint8_t *end, const char *s, Vars *v)
{
    for (; *s; ) {
        if (*s == ' ') { s++; continue; }
        int one = s[1] == ' ' || !s[1];
        if (!one) { if (p >= end || *p != (hexv(s[0]) << 4 | hexv(s[1]))) return 0; p++; s += 2; continue; }
        if (*s == '?') { if (p >= end) return 0; p++; s++; continue; }
        if (end - p < 4) return 0;
        uint32_t x; memcpy(&x, p, 4); p += 4;
        int lower = *s >= 'a'; unsigned k = (unsigned)(*s - (lower ? 'a' : 'A'));
        uint32_t *slot = lower ? v->rel : v->cap, *has = lower ? &v->hasrel : &v->has;
        if (lower) x += PROG(p);
        if (*has >> k & 1) { if (slot[k] != x) return 0; } else { slot[k] = x; *has |= 1u << k; }
        s++;
    }
    return 1;
}
/* number of places where the pattern fits; v gets the first one's variables */
static unsigned search(const char *s, Vars *v, uint32_t *at)
{
    unsigned n = 0; Vars in = *v; const uint8_t *p = g_sec[0].p, *e = p + g_sec[0].n; uint8_t first = (uint8_t)(hexv(s[0]) << 4 | hexv(s[1]));
    *at = 0;
    while (p < e && (p = memchr(p, first, (size_t)(e - p)))) {
        Vars t = in;
        if (match(p, e, s, &t) && !n++) { *v = t; *at = PROG(p); }
        p++;
    }
    return n;
}
static int at_place(uint32_t a, const char *s, Vars *v) { return in_code(a) && match(REAL(a), g_sec[0].p + g_sec[0].n, s, v); }
#define SET(v, L, x) ((v).cap[(L) - 'A'] = (x), (v).has |= 1u << ((L) - 'A'))
#define CAP(v, L) ((v).cap[(L) - 'A'])
#define REL(v, L) ((v).rel[(L) - 'a'])

int fc_function_of(uintptr_t base, uint32_t addr, uint32_t *function, uint32_t *object, unsigned *calls)
{
    uint32_t best = 0, obj = 0; unsigned n = 0;
    if (!sections(base) || !in_code(addr)) return 0;
    for (const uint8_t *p = g_sec[0].p, *e = p + g_sec[0].n - 10; p < e; p++) {
        uint32_t o, r, t;
        if (p[0] != 0xB9 || p[5] != 0xE8) continue;
        memcpy(&o, p + 1, 4); memcpy(&r, p + 6, 4); t = PROG(p + 10) + r;
        if (t > addr || addr - t > 0x1000 || (t & 15) || !in_data(o, 4)) continue;
        if (t > best) { best = t; obj = o; n = 1; } else if (t == best) { n++; if (o != obj) obj = 0; }
    }
    *function = best; *object = obj; *calls = n;
    return best && obj;
}

#define CHECK(cond, what) do { if (!(cond)) { f->failed++; say("  check failed: %s", what); } } while (0)
int fc_find(uintptr_t base, Found *f, FcSay say)
{
    unsigned n, calls; uint32_t at = 0, paused_txt, mp_txt, vcr_txt, mem_txt; Vars v;
    memset(f, 0, sizeof *f);
    if (!sections(base)) { say("  the program's sections are not as expected"); f->failed = 1; return 0; }
#define FIND_TEXT(var, t) var = text(t, &n); say("  text \"%s\": %u time(s), 0x%08X", t, n, (unsigned)var); if (n != 1) var = 0
    FIND_TEXT(paused_txt, "PAUSED"); FIND_TEXT(mp_txt, "A multiplayer event can not be paused");
    FIND_TEXT(vcr_txt, "_vcr%u.tmp"); FIND_TEXT(mem_txt, "?|vcr.tmp");

    /* set pause: stores the byte, then takes the "PAUSED" message away */
    uint32_t disp = 0;
    memset(&v, 0, sizeof v); SET(v, 'T', paused_txt);
    n = paused_txt ? search("8A 44 24 04 88 41 ? 84 C0 75 ? 6A 00 68 T", &v, &at) : 0;
    say("  set pause: %u match(es), 0x%08X", n, (unsigned)at);
    if (n == 1) { f->set_pause = at; disp = REAL(at)[6]; }

    /* the game object: all callers of "set pause" must name the same one */
    if (f->set_pause) {
        unsigned with = 0, other = 0, all = 0;
        for (const uint8_t *p = g_sec[0].p + 5, *e = g_sec[0].p + g_sec[0].n - 5; p < e; p++) {
            uint32_t r, o;
            if (*p != 0xE8) continue;
            memcpy(&r, p + 1, 4); if (PROG(p + 5) + r != f->set_pause) continue;
            all++;
            if (p[-5] != 0xB9) continue;
            memcpy(&o, p - 4, 4); if (!in_data(o, 0x20)) continue;
            if (!f->game) f->game = o;
            if (o == f->game) with++; else other++;
        }
        say("  set pause is called %u time(s), %u with object 0x%08X, %u with another", all, with, (unsigned)f->game, other);
        CHECK(with >= 2 && !other, "callers agree on the game object");
        if (f->game) f->paused = f->game + disp;
    }
    /* session and phase, tested in the main loop before it toggles the pause: "race and green" */
    memset(&v, 0, sizeof v);
    n = search("83 3D S 07 A0 X 75 ? 83 3D H 05", &v, &at);
    say("  session and phase: %u match(es), 0x%08X", n, (unsigned)at);
    if (n == 1 && f->game) {
        f->loop_site = at; f->session = CAP(v, 'S'); f->phase = CAP(v, 'H');
        CHECK(f->session > f->game && f->session < f->paused && f->phase == f->session + 4, "session and phase belong to the game object");
    }
    /* right after it: set pause, then one of two functions that forward to the sound driver */
    if (f->loop_site) {
        struct { uint32_t fn, drv; uint8_t slot; } w[8]; unsigned k = 0; uint32_t mgr = 0;
        for (uint32_t a = f->loop_site; a < f->loop_site + 0x400 && !f->pause_site; a++) {
            const uint8_t *p = REAL(a); uint32_t r;
            if (*p == 0xE8) { memcpy(&r, p + 1, 4); if (a + 5 + r == f->set_pause) f->pause_site = a; }
        }
        for (uint32_t a = f->pause_site + 5; f->pause_site && a < f->pause_site + 0x80 && k < 8; a++) {
            const uint8_t *p = REAL(a); uint32_t r, t;
            if (*p == 0xB9 && !mgr) { memcpy(&r, p + 1, 4); if (in_data(r, 4)) mgr = r; }
            if (*p != 0xE8) continue;
            memcpy(&r, p + 1, 4); t = a + 5 + r; memset(&v, 0, sizeof v);
            if (at_place(t, "8B 0D D 85 C9 74 ? 8B 01 8B 50 ? FF E2", &v)) { w[k].slot = REAL(t)[14]; w[k].fn = t; w[k++].drv = CAP(v, 'D'); }
        }
        say("  pause toggle: set pause called at 0x%08X (+0x%X), %u sound function(s) after it", (unsigned)f->pause_site,
            f->pause_site ? (unsigned)(f->pause_site - f->loop_site) : 0, k);
        for (unsigned i = 0; i < k; i++) say("    0x%08X: driver at 0x%08X, method +0x%02X", (unsigned)w[i].fn, (unsigned)w[i].drv, w[i].slot);
        if (k == 2 && w[0].drv == w[1].drv && w[1].slot == w[0].slot + 4 && in_data(w[0].drv, 4)) {
            f->sound_pause = w[0].fn; f->sound_resume = w[1].fn; f->sound_driver = w[0].drv; f->sound_mgr = mgr;
        }
    }
    /* multiplayer: the call before "can not be paused" */
    memset(&v, 0, sizeof v); SET(v, 'T', mp_txt);
    n = mp_txt ? search("B9 N E8 m 85 C0 74 ? 68 04 03 02 01 6A 03 68 T", &v, &at) : 0;
    say("  multiplayer check: %u match(es), 0x%08X", n, (unsigned)at);
    if (n == 1) {
        f->net = CAP(v, 'N'); f->mp_check = REL(v, 'm');
        CHECK(in_data(f->net, 8), "network object lies in the data section");
        memset(&v, 0, sizeof v);
        if (at_place(f->mp_check, "56 8B F1 8B 46 04 83 B8 M 05", &v)) f->mp_offset = CAP(v, 'M');
        CHECK(f->mp_offset && f->mp_offset < 0x100000, "multiplayer mode field");
    }
    /* heap handle: stored right after a call through the import slot that holds HeapCreate */
    {
        HMODULE k = GetModuleHandleA("kernel32"), kb = GetModuleHandleA("kernelbase"); unsigned good = 0, all = 0;
        uint32_t c1 = (uint32_t)(uintptr_t)GetProcAddress(k, "HeapCreate"), c2 = kb ? (uint32_t)(uintptr_t)GetProcAddress(kb, "HeapCreate") : 0;
        const uint8_t *p = g_sec[0].p, *e = p + g_sec[0].n - 13;
        for (; p < e; p++) {
            uint32_t slot, h, fn;
            if (p[0] != 0xFF || p[1] != 0x15 || p[6] != 0xA3 || p[11] != 0x85 || p[12] != 0xC0) continue;
            memcpy(&slot, p + 2, 4); memcpy(&h, p + 7, 4);
            if (slot < PROG(g_sec[1].p) || slot + 4 > PROG(g_sec[1].p) + g_sec[1].n || !in_data(h, 4)) continue;
            all++; memcpy(&fn, REAL(slot), 4);
            if (fn && (fn == c1 || fn == c2)) { good++; f->heap = h; }
        }
        say("  heap handle: %u candidate(s), %u through HeapCreate, 0x%08X", all, good, (unsigned)f->heap);
        if (good != 1) f->heap = 0;
    }
    /* clocks: times added up in the main loop's function, one of them just before the pause flag is tested */
    if (f->loop_site && fc_function_of(base, f->loop_site, &f->loop_fn, &f->loop_obj, &calls)) {
        const uint8_t *p = REAL(f->loop_fn), *e = REAL(f->loop_site + 0x400); uint32_t real = 0, game = 0; unsigned others = 0;
        for (; p < e; p++) {
            uint32_t x, y;
            if (p[0] == 0x8B && p[1] == 0x0D && p[6] == 0x6A && !p[7] && !f->stopwatch) { memcpy(&x, p + 2, 4); if (in_data(x, 4)) f->stopwatch = x; }
            if (p[0] != 0xDD || p[1] != 0x9E) continue;
            memcpy(&x, p + 2, 4); if (x >= 0x400 || (x & 3)) continue;
            unsigned i; for (i = 0; i < f->nsum && f->sum[i] != x; i++) ;
            if (i == f->nsum && f->nsum < 8) f->sum[f->nsum++] = x;
            for (unsigned g = 6; g < 22 && !real; g++) if (p[g] == 0x80 && p[g + 1] == 0x3D) { memcpy(&y, p + g + 2, 4); if (y == f->paused) real = x; }
        }
        for (unsigned i = 0; i < f->nsum; i++) if (f->sum[i] != real) { game = f->sum[i]; others++; }
        say("  frame timing: function 0x%08X, object 0x%08X, %u call(s), %u time sum(s), stopwatch 0x%08X", (unsigned)f->loop_fn, (unsigned)f->loop_obj,
            calls, f->nsum, (unsigned)f->stopwatch);
        for (unsigned i = 0; i < f->nsum; i++) say("    +0x%X%s", (unsigned)f->sum[i], f->sum[i] == real ? " before the pause test" : "");
        if (!in_data(f->loop_obj, 0x400)) f->nsum = 0;
        else if (f->nsum == 2) {                          /* seen live: the lower one stands still while paused, the other 8 bytes on does not */
            uint32_t lo = f->sum[0] < f->sum[1] ? f->sum[0] : f->sum[1], hi = f->sum[0] ^ f->sum[1] ^ lo;
            CHECK(hi == lo + 8 && (!real || (real == hi && others == 1 && game == lo)), "the two clocks lie side by side");
            f->clock_game = f->loop_obj + lo; f->clock_real = f->loop_obj + hi;
        }
    }
    /* stopwatches: two functions of the same shape, one behind the other, each with its own count and list */
    {
        static const char shape[] = "8B 44 24 04 3B 05 N 7D ? 8D 0C 40 C1 E1 05 03 0D P E8 r C2 04 00"; Vars w;
        memset(&v, 0, sizeof v); n = search(shape, &v, &at);
        for (uint32_t a = at + 0x20; n == 2 && a < at + 0x60; a++) {
            memset(&w, 0, sizeof w);
            if (!at_place(a, shape, &w)) continue;
            if (REL(v, 'r') == REL(w, 'r') && in_data(CAP(v, 'P'), 4) && in_data(CAP(w, 'P'), 4) && in_data(CAP(v, 'N'), 4) && in_data(CAP(w, 'N'), 4)) {
                f->timers[0] = CAP(v, 'P'); f->ntimers[0] = CAP(v, 'N'); f->timers[1] = CAP(w, 'P'); f->ntimers[1] = CAP(w, 'N');
            }
            break;
        }
        say("  stopwatches: %u match(es), lists 0x%08X and 0x%08X", n, (unsigned)f->timers[0], (unsigned)f->timers[1]);
    }
    /* what the replay does (1 records, 2 plays): the number most often compared with 2 that is also set to 1 and to 2 */
    {
        static struct { uint32_t a; unsigned n2, set; } t[512]; unsigned k = 0, i, best = 0, second = 0;
        memset(t, 0, sizeof t);
        for (int pass = 0; pass < 2; pass++)
            for (const uint8_t *p = g_sec[0].p, *e = p + g_sec[0].n - 10; p < e; p++) {
                uint32_t a, x;
                if (!pass ? p[0] != 0xC7 || p[1] != 0x05 : p[0] != 0x83 || p[1] != 0x3D || p[6] != 2) continue;
                memcpy(&a, p + 2, 4); if (!in_data(a, 4) || (a & 3)) continue;
                for (i = 0; i < k && t[i].a != a; i++) ;
                if (!pass) {
                    memcpy(&x, p + 6, 4); if (x != 1 && x != 2) continue;
                    if (i == k) { if (k == 512) continue; t[k++].a = a; }
                    t[i].set |= x;
                } else if (i < k) t[i].n2++;
            }
        for (i = 0; i < k; i++) if (t[i].set == 3) {
            if (t[i].n2 > best) { second = best; best = t[i].n2; f->recorder = t[i].a; } else if (t[i].n2 > second) second = t[i].n2;
        }
        say("  replay state: 0x%08X, compared with 2 at %u place(s), the next candidate at %u", (unsigned)f->recorder, best, second);
        if (best < 10 || best < 2 * second) f->recorder = 0;
        memset(&v, 0, sizeof v);
        n = f->clock_game ? (SET(v, 'C', f->clock_game), search("DD 05 C DD 9D ? ? ? ? B9 O C7 05 R 01 00 00 00 E8", &v, &at)) : 0;
        say("    set to 1 next to the race clock: %u match(es), 0x%08X", n, n == 1 ? (unsigned)CAP(v, 'R') : 0);
        if (n == 1) { CHECK(!f->recorder || f->recorder == CAP(v, 'R'), "both ways name the same replay state"); f->recorder = CAP(v, 'R'); }
    }
    /* replay */
    memset(&v, 0, sizeof v); SET(v, 'T', vcr_txt);
    n = vcr_txt ? search("68 T", &v, &at) : 0; if (n == 1) f->vcr_name = at;
    memset(&v, 0, sizeof v); SET(v, 'T', mem_txt);
    if (mem_txt && search("80 3D K 00 74 ? 8B 4C 24 ? 68 T", &v, &at) == 1) f->vcr_memory = CAP(v, 'K');
    say("  replay: name built at 0x%08X (%u use(s)), record-to-memory flag 0x%08X", (unsigned)f->vcr_name, n, (unsigned)f->vcr_memory);

    return !f->failed && f->set_pause && f->pause_site && f->session && f->mp_offset && f->sound_driver && f->heap && f->clock_game;
}
