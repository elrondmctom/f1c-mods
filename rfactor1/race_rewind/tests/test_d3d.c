/* The plugin against the real Direct3D 9 driver, in a hidden window: object classes, references, render state,
 * the message and a reset; and the keyboard hook. usage: test_d3d.exe <test dll> <pure 0/1> <samples 0/4> <picture.bmp> */
#include <windows.h>
#include <d3d9.h>
#define DIRECTINPUT_VERSION 0x0800
#include <dinput.h>
#include "../find_code.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define TCALL __attribute__((thiscall))
#define G(t, va) (*(t volatile *)(img + (va) - 0x400000))
#define P(va) ((void *)(img + (va) - 0x400000))
typedef TCALL uintptr_t (*M0)(void *);
#define CALL(o, off) (((M0)(*(void ***)(o))[(off) / 4])(o))
static uint8_t *img; static unsigned bad;
#define CHECK(c, what) do { if (!(c)) { printf("  WRONG: %s\n", what); ++bad; } } while (0)
static void *(__cdecl *gcall)(void *fn, int n, ...);
static TCALL void g_pause(uint8_t *self, int on) { self[0x14] = (uint8_t)on; }
static TCALL void g_nop(void *s) { (void)s; }
static LONG WINAPI none7(int a, int b, int c, int d, int e, int f, int g) { (void)a;(void)b;(void)c;(void)d;(void)e;(void)f;(void)g; return -1; }
static LONG WINAPI none9(int a, int b, int c, int d, int e, int f, int g, int h, int i) { (void)a;(void)b;(void)c;(void)d;(void)e;(void)f;(void)g;(void)h;(void)i; return -1; }
static LONG WINAPI none8(int a, int b, int c, int d, int e, int f, int g, int h) { (void)a;(void)b;(void)c;(void)d;(void)e;(void)f;(void)g;(void)h; return -1; }
static void WINAPI one(void *s) { (void)s; }
static void jump(uint32_t va, void *fn) { uint8_t *p = P(va); int32_t d = (int32_t)((uint8_t *)fn - (p + 5)); p[0] = 0xE9; memcpy(p + 1, &d, 4); }
static ULONG refs(void *o) { ((IUnknown *)o)->lpVtbl->AddRef(o); return ((IUnknown *)o)->lpVtbl->Release(o); }
static void *vt(void *o, int i) { return (*(void ***)o)[i]; }
int main(int argc, char **argv)
{
    static const uint8_t code[] = { 0x55,0x8B,0xEC,0x8B,0x4D,0x0C,0x85,0xC9,0x74,0x07,0xFF,0x74,0x8D,0x0C,0x49,0xEB,0xF5,0xFF,0x55,0x08,0xC9,0xC3 };
    (void)argc; int pure = atoi(argv[2]), ms = atoi(argv[3]), i; HRESULT hr;
    HWND w = CreateWindowA("STATIC", "test", WS_OVERLAPPEDWINDOW, 0, 0, 1280, 720, 0, 0, 0, 0);
    IDirect3D9 *d3 = Direct3DCreate9(D3D_SDK_VERSION); IDirect3DDevice9 *dev = NULL;
    D3DPRESENT_PARAMETERS pp = { .BackBufferWidth = 1280, .BackBufferHeight = 720, .BackBufferFormat = D3DFMT_X8R8G8B8, .BackBufferCount = 1, .MultiSampleType = (D3DMULTISAMPLE_TYPE)ms,
        .SwapEffect = D3DSWAPEFFECT_DISCARD, .hDeviceWindow = w, .Windowed = TRUE, .EnableAutoDepthStencil = TRUE, .AutoDepthStencilFormat = D3DFMT_D24S8, .PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE };
    hr = d3->lpVtbl->CreateDevice(d3, 0, D3DDEVTYPE_HAL, w, D3DCREATE_HARDWARE_VERTEXPROCESSING | (pure ? D3DCREATE_PUREDEVICE : 0), &pp, &dev);
    if (FAILED(hr)) { printf("no device %08lX\n", hr); return 2; }
    HMODULE m = LoadLibraryA(argv[1]), k = GetModuleHandleA("kernel32"); if (!m) return 1;
    void *(__cdecl *info)(unsigned) = (void *)GetProcAddress(m, "GetPluginObjectInfo"); void (__cdecl *setbase)(uintptr_t) = (void *)GetProcAddress(m, "TestSetBase"); void (__cdecl *key)(int, int) = (void *)GetProcAddress(m, "TestKey");
    img = VirtualAlloc(NULL, 0xC00000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE); memcpy(P(0x500000), code, sizeof code); { void *c = P(0x500000); memcpy(&gcall, &c, 4); }
    HANDLE heap = HeapCreate(0, 0x1000, 0); G(HANDLE, 0xB79730) = heap; Found *(__cdecl *found)(void) = (void *)GetProcAddress(m, "TestFound");
    static const struct { uint32_t va; const char *n; } imp[] = { {0x6A20D0,"HeapAlloc"}, {0x6A2178,"HeapReAlloc"}, {0x6A2108,"HeapFree"}, {0x6A21E8,"CreateMutexA"}, {0x6A21EC,"CloseHandle"}, {0x6A2260,"CreateFileA"} };
    for (i = 0; i < 6; i++) G(void *, imp[i].va) = (void *)GetProcAddress(k, imp[i].n);
    G(void *, 0x6A2540) = G(void *, 0x6A2544) = G(void *, 0x6A254C) = G(void *, 0x6A250C) = G(void *, 0x6A252C) = G(void *, 0x6A2530) = (void *)one;
    G(void *, 0x6A24A0) = (void *)none8; G(void *, 0x6A24E4) = (void *)none7; G(void *, 0x6A2498) = (void *)none9;
    jump(0x460BC0, (void *)g_pause); jump(0x5697A0, (void *)g_nop); jump(0x5697C0, (void *)g_nop);
    *found() = (Found){ .set_pause = 0x460BC0, .sound_pause = 0x5697A0, .sound_resume = 0x5697C0, .game = 0x779A08, .session = 0x779A14, .phase = 0x779A18, .paused = 0x779A1C, .sound_mgr = 0x863DD8, .sound_driver = 0xB3B090,
        .net = 0xB06F20, .mp_offset = 0x162E0, .heap = 0xB79730, .clock_game = 0x77A9A4, .clock_real = 0x77A9AC, .recorder = 0x9B0000 };
    uint8_t *net = calloc(1, 0x20000), *ren = HeapAlloc(heap, HEAP_ZERO_MEMORY, 0x2600); G(void *, 0xB06F24) = net;
    /* the renderer object of the game: other pointers come first and must not be taken for the device */
    *(uint32_t *)ren = (uint32_t)(uintptr_t)P(0x735264); *(void **)(ren + 0x10) = d3; *(void **)(ren + 0x14) = net; *(void **)(ren + 0x18) = m; *(void **)(ren + 0x1C) = (void *)main; *(void **)(ren + 0x20) = ren; *(uint32_t *)(ren + 0x24) = 0x12345678; *(void **)(ren + 0x24C) = dev;
    setbase((uintptr_t)img); void *o = (void *)CALL(info(0), 0x1C); CALL(o, 0x18);
    /* textures of three pools live before the first point; the game holds one reference each */
    IDirect3DTexture9 *old = NULL, *neu = NULL, *def = NULL; IDirect3DVertexBuffer9 *vb = NULL, *vbm = NULL; IDirect3DVertexDeclaration9 *vd = NULL;
    D3DVERTEXELEMENT9 el[] = { {0,0,D3DDECLTYPE_FLOAT3,0,D3DDECLUSAGE_POSITION,0}, D3DDECL_END() };
    dev->lpVtbl->CreateTexture(dev, 64, 64, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &old, NULL); dev->lpVtbl->CreateTexture(dev, 64, 64, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &def, NULL);
    dev->lpVtbl->CreateVertexBuffer(dev, 256, D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY, 0, D3DPOOL_DEFAULT, &vb, NULL); dev->lpVtbl->CreateVertexBuffer(dev, 256, 0, 0, D3DPOOL_MANAGED, &vbm, NULL);
    dev->lpVtbl->CreateVertexDeclaration(dev, el, &vd);
    CALL(o, 0x20); G(int, 0x779A0C) = 5; G(int, 0x779A14) = 7; G(int, 0x9B0000) = 1; G(int, 0x779A18) = 5; G(double, 0x77A9A4) = 3.0;
    IDirectInput8A *di = NULL; IDirectInputDevice8A *kb = NULL, *mouse = NULL; hr = DirectInput8Create(GetModuleHandleA(NULL), 0x800, &IID_IDirectInput8A, (void **)&di, NULL); CHECK(SUCCEEDED(hr), "DirectInput");
    if (di) { di->lpVtbl->CreateDevice(di, &GUID_SysKeyboard, &kb, NULL); di->lpVtbl->CreateDevice(di, &GUID_SysMouse, &mouse, NULL); }
    void *state0 = kb ? vt(kb, 9) : NULL, *data0 = kb ? vt(kb, 10) : NULL;
    dev->lpVtbl->SetRenderState(dev, D3DRS_FOGCOLOR, 0x123456); dev->lpVtbl->SetTexture(dev, 0, (void *)old);
    CALL(o, 0x30);                                            /* first point at 3 s */
    if (kb && mouse) {
        uint8_t ks[256]; DIDEVICEOBJECTDATA od[8]; DWORD n = 8; DIPROPDWORD pd = { { sizeof pd, sizeof(DIPROPHEADER), 0, DIPH_DEVICE }, 8 }; kb->lpVtbl->SetDataFormat(kb, &c_dfDIKeyboard); kb->lpVtbl->SetProperty(kb, DIPROP_BUFFERSIZE, &pd.diph);
        kb->lpVtbl->SetCooperativeLevel(kb, w, DISCL_BACKGROUND | DISCL_NONEXCLUSIVE); mouse->lpVtbl->SetDataFormat(mouse, &c_dfDIMouse); mouse->lpVtbl->SetProperty(mouse, DIPROP_BUFFERSIZE, &pd.diph); mouse->lpVtbl->SetCooperativeLevel(mouse, w, DISCL_BACKGROUND | DISCL_NONEXCLUSIVE);
        CHECK(vt(kb, 9) != state0 && vt(kb, 10) != data0, "keyboard hooked"); key(VK_CONTROL, 1); key(VK_SHIFT, 1);
        HRESULT a = kb->lpVtbl->Acquire(kb), b = kb->lpVtbl->GetDeviceState(kb, 256, ks), c = kb->lpVtbl->GetDeviceData(kb, sizeof *od, od, &n, 0); DIMOUSESTATE ms1; n = 8;
        HRESULT e = mouse->lpVtbl->Acquire(mouse), f = mouse->lpVtbl->GetDeviceState(mouse, sizeof ms1, &ms1), g = mouse->lpVtbl->GetDeviceData(mouse, sizeof *od, od, &n, 0);
        printf("  keyboard %08lX %08lX %08lX, mouse %08lX %08lX %08lX\n", a, b, c, e, f, g); CHECK(a >= 0 && b >= 0 && c >= 0 && e >= 0 && f >= 0 && g >= 0, "input works through the hook"); key(VK_CONTROL, 0); key(VK_SHIFT, 0);
        kb->lpVtbl->Unacquire(kb); mouse->lpVtbl->Unacquire(mouse); kb->lpVtbl->Release(kb); mouse->lpVtbl->Release(mouse); di->lpVtbl->Release(di);
    }
    CHECK(vt(dev, 17) != NULL && refs(old) >= 1, "device alive");
    dev->lpVtbl->SetRenderState(dev, D3DRS_FOGCOLOR, 0x654321); dev->lpVtbl->SetTexture(dev, 0, NULL);
    ULONG r1 = (ULONG)(uintptr_t)gcall(vt(old, 2), 1, old), r2 = (ULONG)(uintptr_t)gcall(vt(def, 2), 1, def), r3 = (ULONG)(uintptr_t)gcall(vt(vb, 2), 1, vb), r4 = (ULONG)(uintptr_t)gcall(vt(vbm, 2), 1, vbm), r5 = (ULONG)(uintptr_t)gcall(vt(vd, 2), 1, vd);
    CHECK(r2 == 0 && r3 == 0 && r4 == 0, "the game is told the last reference is gone"); CHECK(refs(def) == 1 && refs(vb) == 1 && refs(vbm) == 1 && refs(vd) >= 1 && refs(old) >= 1, "released objects are held back");
    gcall(vt(dev, 23), 9, dev, 64, 64, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &neu, 0); CHECK(neu != NULL, "new texture");
    for (i = 0; i < 50; i++) { void *t = NULL, *s = NULL; gcall(vt(dev, 26), 7, dev, 256, 0x208, 0, 0, &t, 0); CHECK(t && (uintptr_t)gcall(vt(t, 2), 1, t) == 0, "short-lived buffer");   /* one per frame */
        gcall(vt(dev, 38), 3, dev, 0, &s); if (s) gcall(vt(s, 2), 1, s); }
    G(double, 0x77A9A4) = 5.0; key('R', 1); key(VK_CONTROL, 1); key(VK_SHIFT, 1); CALL(o, 0x30); key('R', 0); key(VK_CONTROL, 0); key(VK_SHIFT, 0);
    CHECK(G(double, 0x77A9A4) == 3.0 && G(uint8_t, 0x779A1C) == 1, "rewound and paused");
    if (!pure) { DWORD f = 0; IDirect3DBaseTexture9 *t = NULL; dev->lpVtbl->GetRenderState(dev, D3DRS_FOGCOLOR, &f); dev->lpVtbl->GetTexture(dev, 0, &t); CHECK(f == 0x123456, "render state back"); CHECK((void *)t == (void *)old, "bound texture back"); if (t) t->lpVtbl->Release(t); }
    dev->lpVtbl->SetTexture(dev, 0, NULL);
    CHECK(refs(def) == 1 && refs(vb) == 1 && refs(vbm) == 1, "the game owns its objects again");
    dev->lpVtbl->Clear(dev, 0, NULL, D3DCLEAR_TARGET, 0xFF406080, 1, 0);
    /* the message is drawn at Present; copy the picture from a non-discarding second look */
    { IDirect3DSurface9 *bb = NULL, *plain = NULL, *sys = NULL; D3DLOCKED_RECT lr; dev->lpVtbl->GetBackBuffer(dev, 0, 0, D3DBACKBUFFER_TYPE_MONO, &bb);
      dev->lpVtbl->CreateRenderTarget(dev, 1280, 720, D3DFMT_X8R8G8B8, 0, 0, FALSE, &plain, NULL); dev->lpVtbl->CreateOffscreenPlainSurface(dev, 1280, 720, D3DFMT_X8R8G8B8, D3DPOOL_SYSTEMMEM, &sys, NULL);
      hr = dev->lpVtbl->Present(dev, NULL, NULL, NULL, NULL); CHECK(SUCCEEDED(hr), "present");
      hr = dev->lpVtbl->StretchRect(dev, bb, NULL, plain, NULL, D3DTEXF_NONE); if (SUCCEEDED(hr)) hr = dev->lpVtbl->GetRenderTargetData(dev, plain, sys);
      if (SUCCEEDED(hr) && SUCCEEDED(sys->lpVtbl->LockRect(sys, &lr, NULL, D3DLOCK_READONLY))) {
          BITMAPFILEHEADER fh = { 0x4D42, 54 + 1280 * 720 * 4, 0, 0, 54 }; BITMAPINFOHEADER bh = { 40, 1280, -720, 1, 32, 0, 0, 0, 0, 0, 0 }; unsigned y, x, yellow = 0; FILE *f = fopen(argv[4], "wb"); fwrite(&fh, 14, 1, f); fwrite(&bh, 40, 1, f);
          for (y = 0; y < 720; y++) { uint32_t *l = (uint32_t *)((uint8_t *)lr.pBits + y * lr.Pitch); fwrite(l, 4, 1280, f); for (x = 0; x < 1280; x++) yellow += (l[x] & 0xFFFFFF) == 0xFFD040; }
          fclose(f); sys->lpVtbl->UnlockRect(sys); printf("  message pixels in the picture: %u\n", yellow); CHECK(yellow > 500, "message visible"); } else printf("  picture not readable\n");
      if (bb) { bb->lpVtbl->Release(bb); }
      if (plain) { plain->lpVtbl->Release(plain); }
      if (sys) { sys->lpVtbl->Release(sys); } }
    G(uint8_t, 0x779A1C) = 0; CALL(o, 0x30); G(double, 0x77A9A4) = 3.5;
    CHECK((uintptr_t)gcall(vt(def, 2), 1, def) == 0 && (uintptr_t)gcall(vt(vb, 2), 1, vb) == 0, "released again");   /* held back once more */
    hr = (HRESULT)(uintptr_t)gcall(vt(dev, 16), 2, dev, &pp); printf("  reset with held objects: %08lX\n", hr); CHECK(SUCCEEDED(hr), "reset");
    gcall(vt(old, 2), 1, old); gcall(vt(vbm, 2), 1, vbm); gcall(vt(vd, 2), 1, vd); CALL(o, 0x24); CALL(o, 4);
    dev->lpVtbl->SetTexture(dev, 0, NULL); ULONG left = dev->lpVtbl->Release(dev);
    printf("%s: pure %d, samples %d, releases reported %lu %lu %lu %lu %lu, device references left %lu\n", bad || left ? "FAIL" : "PASS", pure, ms, r1, r2, r3, r4, r5, left);
    return bad || left;
}
