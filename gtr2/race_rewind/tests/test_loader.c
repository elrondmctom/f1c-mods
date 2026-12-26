/* Plays the part of GTR2's plugin loader (same calls, same order, same offsets) against a fake game image. */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef __attribute__((thiscall)) uintptr_t (*M0)(void *);
typedef __attribute__((thiscall)) uintptr_t (*M1)(void *, int);
#define CALL(o, off) (((M0)(*(void ***)(o))[(off) / 4])(o))
#define G(t, va) (*(volatile t *)(img + (va) - 0x400000))
static uint8_t *img;
static void put(uint32_t va, const char *hex) { for (; *hex; hex += 2, va++) { unsigned b; sscanf(hex, "%2x", &b); img[va - 0x400000] = (uint8_t)b; } }
static uintptr_t esp_now(void) { uintptr_t v; __asm__("movl %%esp,%0" : "=r"(v)); return v; }
static DWORD WINAPI sleeper(void *p) { WaitForSingleObject((HANDLE)p, INFINITE); return 0; }
int main(int argc, char **argv)
{
    int fake = argc > 2, wants;
    HMODULE m = LoadLibraryA(argv[1]);
    if (!m) { printf("load failed %lu\n", GetLastError()); return 1; }
    const char *(__cdecl *name)(void) = (void *)GetProcAddress(m, "GetPluginName");
    unsigned (__cdecl *ver)(void) = (void *)GetProcAddress(m, "GetPluginVersion");
    void *(__cdecl *info)(unsigned) = (void *)GetProcAddress(m, "GetPluginObjectInfo");
    void (__cdecl *setbase)(uintptr_t) = (void *)GetProcAddress(m, "TestSetBase");
    if (!name || !ver || !info) { puts("exports missing"); return 1; }
    HANDLE heap = HeapCreate(0, 0x1000, 0), ev = CreateEventA(0, 1, 0, 0);
    if (fake) {
        img = VirtualAlloc(NULL, 0xC00000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        put(0x432900, "538b5c2408568bf18b0d"); put(0x432937, "885e7c5e5bc20400"); put(0x433CC0, "8b44240483ec38578bf9");
        put(0x433705, "e8f6991600"); put(0x59F632, "e8091f0300");
        G(HANDLE, 0xF4125C) = heap; setbase((uintptr_t)img);
        for (int i = 0; i < 200000; i++) if (!HeapAlloc(heap, 0, 16 + i % 900)) return 1;
        for (int i = 0; i < 20; i++) if (!HeapAlloc(heap, 0, 3 << 20)) return 1;
    }
    uintptr_t sp = esp_now();
    void *in = info(0);
    printf("%s v%u: %s | %s | %s | type %u | %s | version %u\n", name(), ver(), (char *)CALL(in, 4), (char *)CALL(in, 8), (char *)CALL(in, 12),
           (unsigned)CALL(in, 16), (char *)CALL(in, 20), (unsigned)CALL(in, 24));
    void *o = (void *)CALL(in, 0x1C);
    CALL(o, 0x18);
    if (fake) {
        int secs = atoi(argv[2]); DWORD t0 = GetTickCount(); HANDLE extra = NULL;
        G(int, 0x944608) = 5; G(int, 0x944610) = 6; G(int, 0x94467C) = 3; CALL(o, 0x20);
        while (GetTickCount() - t0 < (DWORD)secs * 1000) {
            DWORD t = GetTickCount() - t0;
            wants = (CALL(o, 0x28) & 0xFF) | (CALL(o, 0x30) & 0xFF); if (wants) { puts("FAIL asks for data"); return 1; }
            G(int, 0x94467C) = t < 1000 ? 3 : t < (DWORD)secs * 1000 - 1500 ? 5 : 8;
            G(uint8_t, 0x944684) = t > 3000 && t < 4000;
            if (t > 5000 && !extra) extra = CreateThread(0, 0, sleeper, ev, 0, 0);
            if (t > 6000 && t < 6300) Sleep(400);                      /* a deliberate freeze */
            G(int, 0xF3A440)++; if (!G(uint8_t, 0x944684)) G(double, 0xF3A458) += 0.016; G(double, 0xF3A460) += 0.016;
            if (!HeapAlloc(heap, 0, 64)) return 1;                     /* the heap must stay usable */
            Sleep(16);
        }
        CALL(o, 0x24); Sleep(50);
    } else Sleep(300);
    CALL(o, 0x1C); CALL(o, 4); ((M1)(*(void ***)o)[0])(o, 1);          /* unload order of 0x51CBF0 */
    printf("stack %s, heap valid %d\n", sp == esp_now() ? "balanced" : "UNBALANCED", HeapValidate(heap, 0, NULL));
    int freed = FreeLibrary(m);
    printf("FreeLibrary %d, gone %d\n", freed, GetModuleHandleA(strrchr(argv[1], '\\') + 1) == NULL);
    return 0;
}
