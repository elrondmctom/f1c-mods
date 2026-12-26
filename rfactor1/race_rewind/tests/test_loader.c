/* Plays the part of rFactor's plugin loader and frame loop. The program image comes from a file, laid out as Windows
 * would, but only as data: it is never run.
 *   test_loader <test dll> <program.exe> server <seconds>   readable server: known addresses must be found, then a fake session
 *   test_loader <test dll> <program.exe> damaged <1..6>     something is missing or twice: the addresses must not be used
 *   test_loader <dll> <program.exe> closed                  encrypted code: finds nothing, stays harmless
 *   test_loader <dll> - other                               unknown program: stays off */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../find_code.h"
typedef __attribute__((thiscall)) uintptr_t (*M0)(void *);
typedef __attribute__((thiscall)) uintptr_t (*M1)(void *, uintptr_t);
typedef __attribute__((thiscall)) uintptr_t (*M2)(void *, uintptr_t, uintptr_t);
#define VT(o, i) ((*(void ***)(o))[i])
#define CALL(o, i) (((M0)VT(o, i))(o))
#define G(t, va) (*(volatile t *)(img + (va) - 0x400000))
static uint8_t *img; static int bad;
#define WANT(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); bad = 1; } } while (0)
static __attribute__((noinline)) uintptr_t esp_now(void) { uintptr_t v; __asm__("movl %%esp,%0" : "=r"(v)); return v; }

static int load(const char *file, uint32_t *stamp, uint32_t *size)
{
    FILE *f = fopen(file, "rb"); long n; uint8_t *d;
    if (!f) return 0;
    fseek(f, 0, SEEK_END); n = ftell(f); rewind(f); d = malloc((size_t)n);
    if (!d || fread(d, 1, (size_t)n, f) != (size_t)n) return 0;
    fclose(f);
    IMAGE_NT_HEADERS32 *nt = (void *)(d + ((IMAGE_DOS_HEADER *)d)->e_lfanew); IMAGE_SECTION_HEADER *s = IMAGE_FIRST_SECTION(nt);
    *stamp = nt->FileHeader.TimeDateStamp; *size = nt->OptionalHeader.SizeOfImage;
    img = VirtualAlloc(NULL, *size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!img) return 0;
    memcpy(img, d, nt->OptionalHeader.SizeOfHeaders);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        DWORD k = s[i].SizeOfRawData; if (k > s[i].Misc.VirtualSize) k = s[i].Misc.VirtualSize;
        memcpy(img + s[i].VirtualAddress, d + s[i].PointerToRawData, k);
    }
    free(d); return 1;
}
int main(int argc, char **argv)
{
    if (argc < 4) return 2;
    const char *mode = argv[3]; int server = !strcmp(mode, "server"), damaged = !strcmp(mode, "damaged"), arg = argc > 4 ? atoi(argv[4]) : 0;
    uint32_t stamp = 0, size = 0; HANDLE heap = HeapCreate(0, 0x1000, 0);
    HMODULE m = LoadLibraryA(argv[1]); if (!m) { printf("load failed %lu\n", GetLastError()); return 1; }
    const char *(__cdecl *name)(void) = (void *)GetProcAddress(m, "GetPluginName");
    unsigned (__cdecl *ver)(void) = (void *)GetProcAddress(m, "GetPluginVersion"), (__cdecl *count)(void) = (void *)GetProcAddress(m, "GetPluginObjectCount");
    void *(__cdecl *info)(unsigned) = (void *)GetProcAddress(m, "GetPluginObjectInfo");
    void (__cdecl *setup)(uintptr_t, uint32_t, uint32_t) = (void *)GetProcAddress(m, "TestSetup");
    Found *(__cdecl *found)(void) = (void *)GetProcAddress(m, "TestFound");
    WANT(name && ver && count && info); if (bad) return 1;
    if (strcmp(mode, "other")) {
        if (!load(argv[2], &stamp, &size) || !setup) { puts("no program image"); return 1; }
        setup((uintptr_t)img, stamp, size);
    }
    if (server || damaged) {
        G(uint32_t, 0x5BA210) = (uint32_t)(uintptr_t)GetProcAddress(GetModuleHandleA("kernel32"), "HeapCreate");
        G(HANDLE, 0xA4E3EC) = heap;
        for (int i = 0; i < 200000; i++) if (!HeapAlloc(heap, 0, 16 + i % 900)) return 1;
    }
    if (damaged) switch (arg) {
        case 1: G(uint8_t, 0x44E7B4) ^= 1; break;                                           /* set pause changed */
        case 2: memcpy(img + 0x1B8000, img + 0x7389E, 0x20); break;                         /* the session test exists twice */
        case 3: G(uint8_t, 0x5DFA80) = 'X'; break;                                          /* text missing */
        case 4: G(uint32_t, 0x4738D5) += 4; break;                                          /* toggle uses another object */
        case 5: G(uint32_t, 0x4738A0) += 4; break;                                          /* session elsewhere */
        case 6: G(uint32_t, 0x4AEDA8) = 0x7FFFFFF0; break;                                  /* impossible multiplayer field */
    }
    uintptr_t sp = esp_now();
    WANT(count() == 1); WANT(info(1) == NULL);
    void *in = info(0);
    WANT(CALL(in, 4) == 9);                                                                 /* the loader accepts nothing else */
    WANT(CALL(in, 6) == 3);
    printf("%s v%u: %s | %s | %s\n", name(), ver(), (char *)CALL(in, 1), (char *)CALL(in, 3), (char *)CALL(in, 5));
    void *o = (void *)CALL(in, 7);
    WANT((void *)CALL(o, 2) == in);
    ((M1)VT(o, 4))(o, 0); ((M1)VT(o, 5))(o, 0);
    CALL(o, 6);
    if (server) {
        Found *f = found();
        WANT(f->set_pause == 0x44E7B0); WANT(f->loop_site == 0x47389E); WANT(f->pause_site == 0x4738D9); WANT(f->stopwatch == 0x903858); WANT(f->sound_pause == 0x4DBFE0); WANT(f->sound_resume == 0x4DC000);
        WANT(f->mp_check == 0x4AEDA0); WANT(f->game == 0x8F5DAC); WANT(f->session == 0x8F5DB8); WANT(f->phase == 0x8F5DBC); WANT(f->paused == 0x8F5DC0);
        WANT(f->sound_mgr == 0xA10048); WANT(f->sound_driver == 0xA10028); WANT(f->net == 0x9EB57C); WANT(f->mp_offset == 0x16304);
        WANT(f->heap == 0xA4E3EC); WANT(f->loop_fn == 0x473620); WANT(f->loop_obj == 0x903860);
        WANT(f->clock_real == 0x9038EC); WANT(f->clock_game == 0x9038E4); WANT(f->vcr_name == 0x43478E); WANT(f->timers[0] == 0xA46928 && f->ntimers[0] == 0x671010 && f->timers[1] == 0xA46924 && f->ntimers[1] == 0x67100C); WANT(f->recorder == 0x67DF7C); WANT(f->vcr_memory == 0x682A78);
        uint32_t fn = 0, obj = 0; unsigned calls = 0;
        int (__cdecl *fof)(uintptr_t, uint32_t, uint32_t *, uint32_t *, unsigned *) = (void *)GetProcAddress(m, "TestFunctionOf");
        WANT(fof((uintptr_t)img, 0x4D12D1, &fn, &obj, &calls) && fn == 0x4D1280 && obj == 0x66F618 && calls == 1);   /* where the question comes from */
        uint8_t sc[0x1EC] = { 0 }; uint8_t *net = calloc(1, 0x17000); DWORD t0 = GetTickCount(), t, last = 0;
        uint8_t *drv = calloc(1, 0x100); *(int *)(drv + 0x4C) = 32; *(void **)(drv + 0x48) = net; G(void *, 0xA10028) = drv;
        G(void *, 0x9EB580) = net; *(int *)(sc + 64) = 7; *(int *)(sc + 88) = 22;
        CALL(o, 22); CALL(o, 8);
        while ((t = GetTickCount() - t0) < (DWORD)arg * 1000) {
            int phase = t < 1000 ? 4 : t < (DWORD)arg * 1000 - 1000 ? 5 : 8, paused = t > 3000 && t < 4000;
            WANT((CALL(o, 10) & 0xFF) == 0); WANT((CALL(o, 12) & 0xFF) == 0); WANT((CALL(o, 14) & 0xFF) == 0);
            float x = 0.5f; WANT((((M2)VT(o, 18))(o, (uintptr_t)"x", (uintptr_t)&x) & 0xFF) == 0); WANT((((M1)VT(o, 19))(o, (uintptr_t)&x) & 0xFF) == 0); WANT(x == 0.5f);
            G(int, 0x8F5DB8) = 7; G(int, 0x8F5DBC) = phase; G(uint8_t, 0x8F5DC0) = (uint8_t)paused;
            if (!paused) G(double, 0x9038E4) += 0.016;
            G(double, 0x9038EC) += 0.016;
            if (t - last >= 1000 && (CALL(o, 20) & 0xFF)) { last = t; sc[92] = (uint8_t)phase; *(float *)(sc + 68) = (float)G(double, 0x9038E4); ((M1)VT(o, 26))(o, (uintptr_t)sc); }
            WANT((((M1)VT(o, 27))(o, (uintptr_t)sc) & 0xFF) == 0);
            WANT(HeapAlloc(heap, 0, 64) != NULL);
            if (bad) break;
            Sleep(t > 5000 && t < 5020 ? 120 : 15);
        }
        CALL(o, 9); CALL(o, 23); Sleep(50);
    } else {
        Found *f = found ? found() : NULL;
        for (int i = 0; i < 20; i++) { CALL(o, 12); Sleep(15); }
        if (f) {                                                                            /* nothing unsure may be used */
            WANT(!f->session && !f->phase && !f->clock_game && !f->sound_driver);
            if (arg != 2) WANT(!f->paused && !f->game);                                     /* the game object has its own proof (all callers agree) */
            WANT(!f->heap || (damaged && arg <= 3 && f->heap == 0xA4E3EC));                 /* the heap has its own proof (HeapCreate) */
        }
    }
    CALL(o, 1); ((M1)VT(o, 0))(o, 1);                                                       /* unload as at 0x4D0D50 */
    WANT(sp == esp_now()); WANT(HeapValidate(heap, 0, NULL));
    WANT(FreeLibrary(m)); WANT(GetModuleHandleA(strrchr(argv[1], '\\') + 1) == NULL);
    puts(bad ? "FAILED" : "ok"); return bad;
}
