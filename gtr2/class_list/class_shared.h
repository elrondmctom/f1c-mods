/* Shared by the plugin and the setup tool: which program we know, the groups, and class_list.ini. */
#ifndef CLASS_SHARED_H
#define CLASS_SHARED_H
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VT   0x690584u                        /* method table of the class selector */
/* ---- is this the program we know? Bytes that hold no address (the program moves) ---- */
static const struct { uint32_t va; uint8_t n, b[10]; } g_sigs[] = {
    { 0x4E6E7C, 5,  {0xE8,0x8F,0xD5,0xFF,0xFF} },                          /* draw: call hints     */
    { 0x4E696A, 5,  {0xE8,0x31,0xE2,0xFF,0xFF} },                          /* mouse: call hit test */
    { 0x4E4410, 10, {0x81,0xEC,0x28,0x02,0x00,0x00,0x53,0x33,0xDB,0x56} }, /* hints                */
    { 0x4E4BA0, 10, {0x83,0xEC,0x0C,0x8B,0x41,0x58,0x53,0x89,0x44,0x24} }, /* hit test             */
    { 0x4A3170, 6,  {0x8B,0x81,0x58,0x03,0x00,0x00} },                     /* use class [+0x358]   */
    { 0x4B59D0, 10, {0x56,0x8B,0xF1,0x8B,0x86,0x58,0x03,0x00,0x00,0x50} }, /* show its name        */
    { 0x4075E0, 10, {0x8B,0x54,0x24,0x04,0x85,0xD2,0x78,0x1B,0x3B,0x51} }, /* list: item n         */
    { 0x60D710, 4,  {0x8B,0x41,0x0C,0xC3} },                               /* list: count          */
    { 0x4E6450, 10, {0x8B,0x44,0x24,0x04,0x83,0xEC,0x08,0x56,0x57,0x8B} }, /* draw text            */
    { 0x4E6390, 10, {0x8B,0x44,0x24,0x04,0x53,0x8B,0x5C,0x24,0x10,0x55} }, /* measure text         */
    { 0x4E2880, 1,  {0xA1} },                                              /* screen size          */
    { 0x4D3030, 10, {0x56,0x8B,0xF1,0xE8,0xC8,0xED,0xFF,0xFF,0x84,0xC0} }, /* selector: press      */
    { 0x4D30B0, 10, {0x56,0x8B,0xF1,0xE8,0x48,0xED,0xFF,0xFF,0x84,0xC0} }, /* selector: release    */
    { 0x4DDF90, 10, {0x83,0xEC,0x08,0x53,0x56,0x8B,0xF1,0x8B,0x86,0xF4} }, /* selector: draw       */
    { 0x4D5E20, 8,  {0x83,0xEC,0x08,0x56,0x8B,0xF1,0x8D,0x44} },           /* selector: which part */
};
static const struct { uint32_t slot, va; } g_slots[] = {
    { 0x00, 0x4D1890 }, { 0x18, 0x4DDF90 }, { 0x4C, 0x5C5BC0 }, { 0x5C, 0x4D1720 }, { 0x84, 0x4D3030 }, { 0x88, 0x4D30B0 }, { 0x8C, 0x4D2F40 },
    { 0x64, 0x4BF970 }, { 0x68, 0x4BF970 }, { 0xAC, 0x4D5E20 }, { 0xB8, 0x4B59D0 } };

/* ---- groups ---- */
enum { GT, PROTO, HISTORIC, TOURING, SUPERT, V8, SINGLE, HOURS, OTHER, GROUPS, MAXG = 24 };
static char g_title[MAXG][40] = { "GTR2 AND GT", "PROTOTYPES AND LE MANS", "HISTORIC", "TOURING CARS", "SUPER TOURING", "V8", "SINGLE SEATERS AND CUPS", "24 HOURS", "OTHER" };
static int g_groups = GROUPS;
static const struct { const char *start; int group; } g_rule[] = {        /* start of the file name without "SIM_"; first match counts */
    {"24H",HOURS},
    {"ST_",SUPERT},{"SUPER_TOURING",SUPERT},{"FIAGT",GT},{"BPR",GT},{"HQ",GT},{"OFFICIAL",GT},{"SingleMakes",GT},{"Specials",GT},{"WSGT",GT},{"SUPER_GT",GT},
    {"PROTO",PROTO},{"LM_",PROTO},{"WSC_",PROTO},{"IMSA",PROTO},{"Grand AM",PROTO},
    {"0",HISTORIC},{"1",HISTORIC},{"Absolute_Can-Am",HISTORIC},{"BMWM1",HISTORIC},{"GTC",HISTORIC},{"Legend",HISTORIC},{"Historic",HISTORIC},{"SPA71",HISTORIC},
    {"TCL",HISTORIC},{"Trackaholics",HISTORIC},{"WSCC1967",HISTORIC},
    {"BTCC",TOURING},{"DTM",TOURING},{"DRM",TOURING},{"MRS_DTM",TOURING},{"FRM_TOURING",TOURING},{"eSR_WTCS",TOURING},
    {"V8",V8},{"FVR",V8},{"MMMV8",V8},
    {"A1GP",SINGLE},{"FMASTER",SINGLE},{"FORMULA",SINGLE},{"Superleague",SINGLE},{"CATERHAM",SINGLE},{"SRF",SINGLE},{"2CV",SINGLE},{"MAZ",SINGLE} };
static const struct { const char *word; int group; } g_word[] = {         /* then a word in the class name or file name */
    {"super touring",SUPERT},{"supertouring",SUPERT},{"touring",TOURING},{"wtcc",TOURING},{"btcc",TOURING},{"dtm",TOURING},{"tcr",TOURING},
    {"v8",V8},{"proto",PROTO},{"le mans",PROTO},{"lemans",PROTO},{"lmp",PROTO},{"group c",PROTO},{"imsa",PROTO},{"alms",PROTO},
    {"historic",HISTORIC},{"legend",HISTORIC},{"classic",HISTORIC},{"formula",SINGLE},{"cup",SINGLE},{"trophy",SINGLE},{"kart",SINGLE},
    {"gt",GT},{"gt1",GT},{"gt2",GT},{"gt3",GT},{"gt4",GT} };
static const struct { const char *file, *name; } g_clearer[] = {          /* names that say too little without their group */
    {"SIM_OFFICIAL.gdb","GTR2 - All cars"},{"SIM_SingleMakes.gdb","GTR2 - Single makes"},{"SIM_Specials.gdb","GTR2 - Specials"} };

static int letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'); }
static int has_word(const char *s, const char *w)                         /* whole words only */
{
    size_t n = strlen(w); const char *p;
    for (p = s; *p; p++) if (!_strnicmp(p, w, n) && (p == s || !letter(p[-1])) && !letter(p[n])) return 1;
    return 0;
}
static int guess_group(const char *file, const char *name)
{
    const char *f = _strnicmp(file, "SIM_", 4) ? file : file + 4; size_t k;
    for (k = 0; k < sizeof g_rule / sizeof *g_rule; k++) if (!_strnicmp(f, g_rule[k].start, strlen(g_rule[k].start))) return g_rule[k].group;
    for (k = 0; k < sizeof g_word / sizeof *g_word; k++) if (has_word(name, g_word[k].word) || has_word(f, g_word[k].word)) return g_word[k].group;
    return OTHER;
}
static const char *clearer_name(const char *file)
{
    size_t k;
    for (k = 0; k < sizeof g_clearer / sizeof *g_clearer; k++) if (!lstrcmpiA(file, g_clearer[k].file)) return g_clearer[k].name;
    return NULL;
}
static int group_of(const char *title)                                    /* a new title makes a new group */
{
    int i;
    for (i = 0; i < g_groups; i++) if (!lstrcmpiA(g_title[i], title)) return i;
    if (!*title || g_groups == MAXG) return OTHER;
    snprintf(g_title[g_groups], sizeof *g_title, "%s", title);
    return g_groups++;
}

/* ---- class_list.ini: "file.gdb = GROUP | own name ; what the game calls it" ---- */
typedef struct { char file[128], group[40], name[64]; int removed, seen; } Entry;
#define MAXE 1024
static Entry g_entry[MAXE]; static int g_entries;
static void put_text(char *d, size_t size, const char *s, size_t n)       /* trimmed copy */
{
    while (n && (*s == ' ' || *s == '\t')) { ++s; --n; }
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r' || s[n - 1] == '\n')) --n;
    if (n >= size) n = size - 1;
    memmove(d, s, n); d[n] = 0;
}
static Entry *entry_of(const char *file) { int i; for (i = 0; i < g_entries; i++) if (!lstrcmpiA(g_entry[i].file, file)) return &g_entry[i]; return NULL; }
static int read_ini(const char *path, char *folder, size_t size)          /* 1 if there is such a file */
{
    char l[1024], sec[32] = "", *e, *b; FILE *f = fopen(path, "r"); Entry *n;
    g_entries = 0;
    if (!f) return 0;
    while (fgets(l, sizeof l, f)) {
        char *s = l; while (*s == ' ' || *s == '\t') ++s;
        if (*s == '[') { e = strchr(s, ']'); if (e) put_text(sec, sizeof sec, s + 1, (size_t)(e - s - 1)); continue; }
        if (*s == ';' || !(e = strchr(s, '='))) continue;
        if (!lstrcmpiA(sec, "Game") && folder && !_strnicmp(s, "Folder", 6)) { put_text(folder, size, e + 1, strlen(e + 1)); continue; }
        if ((lstrcmpiA(sec, "Classes") && lstrcmpiA(sec, "Removed")) || g_entries == MAXE) continue;
        n = &g_entry[g_entries]; memset(n, 0, sizeof *n);
        put_text(n->file, sizeof n->file, s, (size_t)(e - s)); ++e;
        e[strcspn(e, ";\r\n")] = 0;
        b = strchr(e, '|');
        put_text(n->group, sizeof n->group, e, b ? (size_t)(b - e) : strlen(e));
        if (b) put_text(n->name, sizeof n->name, b + 1, strlen(b + 1));
        n->removed = !lstrcmpiA(sec, "Removed");
        if (*n->file && !entry_of(n->file)) ++g_entries;
    }
    fclose(f);
    return 1;
}
#endif
