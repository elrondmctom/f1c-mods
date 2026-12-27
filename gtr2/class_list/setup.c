/* GTR2 class list setup: registers every class of a GTR2 folder in class_list.ini and puts the plugin (carried inside this program)
 * into Plugins\. Run it after a reinstall or after adding or removing mods. See README.md.
 * Writes only class_list.ini and class_list.ini.bak beside itself, and Plugins\GTR2ClassList.dll and Plugins\class_list.ini in the game. */
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <shlobj.h>
#include <io.h>
#include "class_shared.h"
#define VERSION "0.2.0"

typedef struct { char file[128], name[64]; int group; } Found;
static Found g_found[MAXE]; static int g_nfound, g_over;
static char g_name[MAXE][64];                 /* own names, beside g_found */
static int g_quiet;

static int is_file(const char *p) { DWORD a = GetFileAttributesA(p); return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY); }
static int is_dir(const char *p)  { DWORD a = GetFileAttributesA(p); return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY); }
static int is_game(const char *dir)
{
    char p[MAX_PATH + 32];
    if (!*dir || strlen(dir) >= MAX_PATH - 40) return 0;
    snprintf(p, sizeof p, "%s\\GTR2.exe", dir); if (!is_file(p)) return 0;
    snprintf(p, sizeof p, "%s\\GameData", dir); return is_dir(p);
}
static int done(int r)
{
    if (!g_quiet) { printf("\nPress Enter to close."); fflush(stdout); getchar(); }
    return r;
}
static int ask_folder(char *dir)
{
    BROWSEINFOA b = { .lpszTitle = "Choose the folder that holds GTR2.exe", .ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE }; LPITEMIDLIST l; int ok;
    CoInitialize(NULL);
    l = SHBrowseForFolderA(&b); ok = l && SHGetPathFromIDListA(l, dir); CoTaskMemFree(l);
    return ok;
}

/* The same bytes the plugin checks, read from the file. 0 = known. */
static uint8_t *load(const char *path, DWORD *n)
{
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL); uint8_t *b = NULL;
    if (h == INVALID_HANDLE_VALUE) return NULL;
    *n = GetFileSize(h, NULL);
    if (*n && *n != INVALID_FILE_SIZE && (b = malloc(*n)) && (!ReadFile(h, b, *n, n, NULL))) { free(b); b = NULL; }
    CloseHandle(h);
    return b;
}
static const uint8_t *at(const uint8_t *b, DWORD n, uint32_t va, uint32_t len)
{
    const IMAGE_DOS_HEADER *d = (const void *)b; const IMAGE_NT_HEADERS32 *h; const IMAGE_SECTION_HEADER *s; int i;
    if (n < sizeof *d || d->e_magic != IMAGE_DOS_SIGNATURE || d->e_lfanew < 0 || (DWORD)d->e_lfanew > n - sizeof *d || (DWORD)d->e_lfanew + sizeof *h > n) return NULL;
    h = (const void *)(b + d->e_lfanew);
    if (h->Signature != IMAGE_NT_SIGNATURE || h->OptionalHeader.ImageBase != 0x400000) return NULL;
    s = IMAGE_FIRST_SECTION(h);
    for (i = 0; i < h->FileHeader.NumberOfSections && (const uint8_t *)(s + i + 1) <= b + n; i++) {
        uint32_t o = va - 0x400000 - s[i].VirtualAddress;
        if (va >= 0x400000 + s[i].VirtualAddress && o < s[i].SizeOfRawData && len <= s[i].SizeOfRawData - o)
            return s[i].PointerToRawData <= n && s[i].SizeOfRawData <= n - s[i].PointerToRawData ? b + s[i].PointerToRawData + o : NULL;
    }
    return NULL;
}
static int known_program(const char *path)
{
    DWORD n = 0; uint8_t *b = load(path, &n); const uint8_t *p; size_t i; int ok = b != NULL;
    for (i = 0; ok && i < sizeof g_sigs / sizeof *g_sigs; i++) ok = (p = at(b, n, g_sigs[i].va, g_sigs[i].n)) && !memcmp(p, g_sigs[i].b, g_sigs[i].n);
    for (i = 0; ok && i < sizeof g_slots / sizeof *g_slots; i++) ok = (p = at(b, n, VT + g_slots[i].slot, 4)) && !memcmp(p, &g_slots[i].va, 4);
    free(b);
    return ok;
}

/* ---- the classes the game will list: SIM*.gdb and, for endurance events, 24H*.gdb ---- */
static void read_name(const char *path, const char *file, char *name, size_t size)
{
    char l[512], *s, *e; FILE *f = fopen(path, "r");
    *name = 0;
    while (f && fgets(l, sizeof l, f)) {
        for (s = l; *s == ' ' || *s == '\t'; s++) ;
        if (_strnicmp(s, "Game Name", 9) || !(s = strchr(s, '='))) continue;
        if ((e = strstr(s, "//"))) *e = 0;
        put_text(name, size, s + 1, strlen(s + 1)); break;
    }
    if (f) fclose(f);
    if (!*name) put_text(name, size, file, strlen(file));
}
static void scan(const char *game, const char *what)
{
    char p[MAX_PATH * 2]; WIN32_FIND_DATAA d; HANDLE h; size_t n;
    snprintf(p, sizeof p, "%s\\GameData\\%s*.gdb", game, what);
    if ((h = FindFirstFileA(p, &d)) == INVALID_HANDLE_VALUE) return;
    do {
        Found *f = &g_found[g_nfound]; n = strlen(d.cFileName);
        if ((d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || n < 5 || lstrcmpiA(d.cFileName + n - 4, ".gdb")) continue;
        if (g_nfound == MAXE || n >= sizeof f->file || strpbrk(d.cFileName, "=;")) { ++g_over; continue; }
        strcpy(f->file, d.cFileName);
        snprintf(p, sizeof p, "%s\\GameData\\%s", game, f->file); read_name(p, f->file, f->name, sizeof f->name);
        ++g_nfound;
    } while (FindNextFileA(h, &d));
    FindClose(h);
}
static int order(const void *a, const void *b)
{
    const Found *p = &g_found[*(const int *)a], *q = &g_found[*(const int *)b]; int c = p->group - q->group;
    if (!c) c = lstrcmpiA(p->name, q->name);
    return c ? c : lstrcmpiA(p->file, q->file);
}

/* ---- writing: a new file first, then swapped in ---- */
static int put_file(const char *path, const void *b, DWORD n)
{
    char t[MAX_PATH + 48]; HANDLE h; DWORD w = 0, old = 0; uint8_t *o = load(path, &old); int same = o && old == n && !memcmp(o, b, n), ok;
    free(o);
    if (same) return 1;
    snprintf(t, sizeof t, "%s.new", path);
    if ((h = CreateFileA(t, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL)) == INVALID_HANDLE_VALUE) return 0;
    ok = WriteFile(h, b, n, &w, NULL) && w == n;
    CloseHandle(h);
    if (!ok || !MoveFileExA(t, path, MOVEFILE_REPLACE_EXISTING)) { DWORD e = GetLastError(); DeleteFileA(t); SetLastError(e); return 0; }
    return 2;
}
static const char *why(void)
{
    static char m[96]; DWORD e = GetLastError();
    if (e == ERROR_SHARING_VIOLATION || e == ERROR_USER_MAPPED_FILE) return "it is in use. Close GTR2 and run this again";
    if (e == ERROR_ACCESS_DENIED) return "access denied. Close GTR2 and run this again; if that does not help, run it as administrator";
    snprintf(m, sizeof m, "Windows error %lu", e); return m;
}
static char *g_text; static size_t g_len, g_room;
static void add(const char *fmt, ...)
{
    va_list ap; int n;
    if (g_room - g_len < 2048) { char *p = realloc(g_text, g_room += 65536); if (!p) exit(1); g_text = p; }
    va_start(ap, fmt); n = vsnprintf(g_text + g_len, 2048, fmt, ap); va_end(ap);
    if (n > 0) g_len += (size_t)(n < 2048 ? n : 2047);
}

int main(int argc, char **argv)
{
    static int idx[MAXE], fresh[MAXE]; static char own[MAX_PATH], ini[MAX_PATH + 16], bak[MAX_PATH + 32], game[MAX_PATH], p[MAX_PATH * 2], memory[MAX_PATH];
    int i, had, news = 0, gone = 0, back = 0, w, d, group = -1; char *s; HRSRC res; const void *dll; DWORD ndll; Entry *e;
    SetConsoleOutputCP(1252);
    for (i = 1; i < argc; i++) if (!strcmp(argv[i], "/quiet")) g_quiet = 1; else snprintf(game, sizeof game, "%s", argv[i]);
    if (!_isatty(0)) g_quiet = 1;
    printf("GTR2 class list setup " VERSION "\n\n");
    GetModuleFileNameA(NULL, own, sizeof own); if ((s = strrchr(own, '\\'))) *s = 0;
    snprintf(ini, sizeof ini, "%s\\class_list.ini", own); snprintf(bak, sizeof bak, "%s.bak", ini);
    had = read_ini(ini, memory, sizeof memory);
    while (*game && (game[strlen(game) - 1] == '\\' || game[strlen(game) - 1] == '"')) game[strlen(game) - 1] = 0;
    if (*game) { if (!is_game(game)) { printf("No GTR2 in %s (GTR2.exe and GameData are needed). Nothing changed.\n", game); return done(1); } }
    else if (is_game(memory)) strcpy(game, memory);
    else if (is_game(own)) strcpy(game, own);
    else {
        if (g_quiet) { printf("GTR2 folder not known. Give it as an argument. Nothing changed.\n"); return done(1); }
        if (*memory) printf("GTR2 is no longer in %s.\n", memory);
        printf("Please choose the GTR2 folder in the window that opens.\n");
        if (!ask_folder(game) || !is_game(game)) { printf("That is not a GTR2 folder. Nothing changed.\n"); return done(1); }
    }
    printf("Game folder: %s\n", game);
    scan(game, "SIM"); scan(game, "24H");
    if (!g_nfound) { printf("No classes in GameData. Nothing changed.\n"); return done(1); }

    /* what is known keeps its group and own name, also when it was removed and comes back */
    for (i = 0; i < g_nfound; i++) {
        Found *f = &g_found[i]; idx[i] = i;
        if ((e = entry_of(f->file))) { f->group = *e->group ? group_of(e->group) : guess_group(f->file, f->name); strcpy(g_name[i], e->name); if (e->removed) { fresh[i] = 2; ++back; } e->seen = 1; }
        else { f->group = guess_group(f->file, f->name); fresh[i] = 1; ++news; }
    }
    qsort(idx, (size_t)g_nfound, sizeof *idx, order);
    add("; Classes of GTR2, for the class list plugin. Written by GTR2ClassListSetup.exe.\n"
        "; To change the list, edit this file beside GTR2ClassListSetup.exe and run it; the copy in Plugins is overwritten.\n"
        "; file = GROUP            another group; a new title makes a new group\n"
        "; file = GROUP | name     also another name in the list\n"
        "; After \";\" stands the game's own name. Groups and names you set are kept; other comments are not.\n\n[Game]\nFolder = %s\n\n[Classes]\n", game);
    for (i = 0; i < g_nfound; i++) {
        Found *f = &g_found[idx[i]];
        if (f->group != group) { add("%s", group < 0 ? "" : "\n"); group = f->group; }
        add("%s = %s%s%s ; %s\n", f->file, g_title[f->group], *g_name[idx[i]] ? " | " : "", g_name[idx[i]], f->name);
    }
    add("\n; no longer in the game; used again if they come back\n[Removed]\n");
    for (i = 0; i < g_entries; i++) if (!g_entry[i].seen) {
        e = &g_entry[i]; if (!e->removed) ++gone;
        add("%s = %s%s%s\n", e->file, e->group, *e->name ? " | " : "", e->name);
    }

    printf("%d classes registered", g_nfound);
    if (had) printf(": %d new, %d back again, %d removed", news, back, gone);
    printf(".\n");
    for (i = 0; had && i < g_nfound; i++) if (fresh[idx[i]]) printf("  %s  %s  (%s)\n", fresh[idx[i]] == 1 ? "new " : "back", clearer_name(g_found[idx[i]].file) ? clearer_name(g_found[idx[i]].file) : g_found[idx[i]].name, g_title[g_found[idx[i]].group]);
    for (i = 0; i < g_entries; i++) if (!g_entry[i].seen && !g_entry[i].removed) printf("  gone  %s\n", g_entry[i].file);
    if (g_over) printf("%d class files have a name that cannot be registered; the plugin still lists them.\n", g_over);

    /* the plugin first: while the game runs this fails, and then nothing else is changed */
    res = FindResourceA(NULL, MAKEINTRESOURCEA(1), (LPCSTR)RT_RCDATA); dll = res ? LockResource(LoadResource(NULL, res)) : NULL; ndll = res ? SizeofResource(NULL, res) : 0;
    if (!dll || !ndll) { printf("The plugin is missing from this program. Nothing changed.\n"); return done(1); }
    snprintf(p, sizeof p, "%s\\Plugins", game);
    if (!is_dir(p) && !CreateDirectoryA(p, NULL)) { printf("Cannot create %s: %s.\n", p, why()); return done(1); }
    snprintf(p, sizeof p, "%s\\Plugins\\GTR2ClassList.dll", game);
    if (!(d = put_file(p, dll, ndll))) { printf("Cannot write %s: %s. Nothing changed.\n", p, why()); return done(1); }
    printf("Plugin: %s\n", d == 2 ? "installed" : "already up to date");
    if (had) { DWORD n = 0; uint8_t *o = load(ini, &n); if (!o || n != g_len || memcmp(o, g_text, n)) CopyFileA(ini, bak, FALSE); free(o); }
    if (!(w = put_file(ini, g_text, (DWORD)g_len))) { printf("Cannot write %s: %s.\n", ini, why()); return done(1); }
    snprintf(p, sizeof p, "%s\\Plugins\\class_list.ini", game);
    if (!put_file(p, g_text, (DWORD)g_len)) { printf("Cannot write %s: %s.\n", p, why()); return done(1); }
    printf("List: %s\n", w == 2 ? "updated" : "unchanged");
    snprintf(p, sizeof p, "%s\\GTR2.exe", game);
    if (!known_program(p)) {
        printf("\nATTENTION: this GTR2.exe is not the \"Digital\" (Steam) version, so the plugin will stay off.\n"
               "With the HQ Anniversary patch: run GTR2_SETUP.CMD, choose GTR2 DIGITAL, then start the game. This tool need not run again.\n");
        return done(2);
    }
    printf("\nReady. The list is on the car class page: click the class name.\n");
    return done(0);
}
