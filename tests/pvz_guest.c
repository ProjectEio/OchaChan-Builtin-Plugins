// Cross-compile as a 32-bit Windows GUI fixture. No game code or assets.
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <ddraw.h>
#ifdef OCHA_FEX_DIRECT
#include <initguid.h>
#include <d3d.h>
int _fltused;
#endif

static void record(const char *text) {
    HANDLE out = CreateFileA("guest.txt", FILE_APPEND_DATA, FILE_SHARE_READ, 0,
                             OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    DWORD len;
    WriteFile(out, text, lstrlenA(text), &len, 0);
    CloseHandle(out);
}

#ifdef OCHA_FEX_DIRECT
// Emit the presenter's exact straight-line Lock -> Unlock sequence. Keep the
// pixel-consuming lock below in the same scene so it must still read back.
static __declspec(noinline) void presentFence(LPDIRECTDRAWSURFACE *slots, DDSURFACEDESC *desc) {
    __asm {
        mov edi, slots
        mov edx, desc
        xor ebx, ebx
        mov eax, [edi + 68h]
        mov ecx, [eax]
        push ebx
        push 11h
        push edx
        push ebx
        push eax
        call dword ptr [ecx + 64h]
        mov eax, [edi + 68h]
        mov ecx, [eax]
        mov edx, [ecx + 80h]
        push ebx
        push eax
        call edx
    }
}

// Exercise the same TL vertex layout and read-only target lock as the DX7
// presenter. This lock actually consumes pixels, so it must never be elided.
static void testD3D(LPDIRECTDRAW dd, LPDIRECTDRAWSURFACE primary) {
    LPDIRECT3D7 d3d;
    LPDIRECT3DDEVICE7 dev;
    LPDIRECTDRAWSURFACE target, texture;
    DDSURFACEDESC desc = {0};
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
    desc.dwWidth = 800;
    desc.dwHeight = 600;
    desc.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_3DDEVICE;
    if (FAILED(IDirectDraw_CreateSurface(dd, &desc, &target, 0)) ||
        FAILED(IDirectDraw_QueryInterface(dd, &IID_IDirect3D7, (void **)&d3d)) ||
        FAILED(IDirect3D7_CreateDevice(d3d, &IID_IDirect3DHALDevice,
                                       (LPDIRECTDRAWSURFACE7)target, &dev)))
        ExitProcess(8);
    desc.dwWidth = 2;
    desc.dwHeight = 1;
    desc.ddsCaps.dwCaps = DDSCAPS_TEXTURE;
    if (FAILED(IDirectDraw_CreateSurface(dd, &desc, &texture, 0)) ||
        FAILED(IDirectDrawSurface_Lock(texture, 0, &desc, DDLOCK_WAIT, 0)))
        ExitProcess(11);
    ((DWORD *)desc.lpSurface)[0] = 0xff00ff00;
    ((DWORD *)desc.lpSurface)[1] = 0xffff0000;
    IDirectDrawSurface_Unlock(texture, 0);
    DWORD state = 0;
    IDirect3DDevice7_SetRenderState(dev, D3DRENDERSTATE_ALPHAREF, 37);
    IDirect3DDevice7_GetRenderState(dev, D3DRENDERSTATE_ALPHAREF, &state);
    if (state != 37) ExitProcess(12);
    IDirect3DDevice7_SetTextureStageState(dev, 0, D3DTSS_ADDRESS, D3DTADDRESS_WRAP);
    IDirect3DDevice7_GetTextureStageState(dev, 0, D3DTSS_ADDRESSV, &state);
    if (state != D3DTADDRESS_WRAP) ExitProcess(13);
    IDirect3DDevice7_BeginScene(dev);
    IDirect3DDevice7_Clear(dev, 0, 0, D3DCLEAR_TARGET, 0xff112233, 1.0f, 0);
    D3DTLVERTEX quad[4] = {0};
    for (unsigned i = 0; i < 4; ++i) {
        quad[i].sx = i & 1 ? 604.f : 596.f;
        quad[i].sy = i & 2 ? 304.f : 296.f;
        quad[i].rhw = 1.f;
        quad[i].color = 0xff4080c0;
    }
    for (unsigned i = 0; i < 2048; ++i)
        IDirect3DDevice7_DrawPrimitive(dev, D3DPT_TRIANGLESTRIP, D3DFVF_TLVERTEX, quad, 4, 0);
    WORD order[] = {0, 1, 3, 2};
    for (unsigned i = 0; i < 4; ++i) {
        quad[i].sx -= 200.f;
        quad[i].color = 0xffcc7722;
    }
    IDirect3DDevice7_DrawIndexedPrimitive(dev, D3DPT_TRIANGLEFAN, D3DFVF_TLVERTEX,
                                         quad, 4, order, 4, 0);
    // Same texture, different sampler. U=1.25 wraps to green or clamps to blue.
    IDirect3DDevice7_SetTexture(dev, 0, (LPDIRECTDRAWSURFACE7)texture);
    for (unsigned i = 0; i < 4; ++i) {
        quad[i].sx -= 200.f;
        quad[i].color = 0xffffffff;
        quad[i].tu = 1.25f;
    }
    IDirect3DDevice7_DrawPrimitive(dev, D3DPT_TRIANGLESTRIP, D3DFVF_TLVERTEX, quad, 4, 0);
    IDirect3DDevice7_SetTextureStageState(dev, 0, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
    for (unsigned i = 0; i < 4; ++i)
        quad[i].sx -= 100.f;
    IDirect3DDevice7_DrawPrimitive(dev, D3DPT_TRIANGLESTRIP, D3DFVF_TLVERTEX, quad, 4, 0);
    IDirect3DDevice7_EndScene(dev);
    LPDIRECTDRAWSURFACE slots[27];
    slots[26] = target;
    presentFence(slots, &desc);
    if (FAILED(IDirectDrawSurface_Lock(target, 0, &desc, DDLOCK_READONLY | DDLOCK_WAIT, 0)))
        ExitProcess(9);
    const DWORD *px = desc.lpSurface;
    if (px[0] != 0xff332211 || px[300 * 800 + 100] != 0xffff0000 ||
        px[300 * 800 + 200] != 0xff00ff00 || px[300 * 800 + 400] != 0xff2277cc ||
        px[300 * 800 + 600] != 0xffc08040)
        ExitProcess(10);
    IDirectDrawSurface_Unlock(target, 0);
    record("D3D7 READBACK\n");
    IDirectDrawSurface_Blt(primary, 0, target, 0, DDBLT_WAIT, 0);
    IDirect3DDevice7_Release(dev);
    IDirect3D7_Release(d3d);
    IDirectDrawSurface_Release(texture);
    IDirectDrawSurface_Release(target);
}
#endif

static LRESULT CALLBACK window(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP || msg == WM_RBUTTONDOWN || msg == WM_RBUTTONUP) {
        char point[64];
        wsprintfA(point, "MOUSE %u %d %d\n", msg, (short)LOWORD(l), (short)HIWORD(l));
        record(point);
    }
    if (msg == WM_LBUTTONUP) {
        int x = LOWORD(l), y = HIWORD(l);
        record(x >= 380 && x <= 420 && y >= 280 && y <= 320 ? "CENTER\n" : "OFFCENTER\n");
        PostQuitMessage(0);
        return 0;
    }
#ifdef OCHA_FEX_DIRECT
    if (msg == WM_CHAR && w == 'A') record("KEY_A\n");
#endif
    if (msg == WM_TIMER) PostQuitMessage(1);
    return DefWindowProcA(hwnd, msg, w, l);
}

void start(void) {
    record("START\n");
    record(GetACP() == 936 ? "CP936\n" : "OTHER_CODEPAGE\n");
    if (GetFileAttributesA("main.pak") != INVALID_FILE_ATTRIBUTES)
        record("PAK\n");
    if (GetFileAttributesA("properties\\LawnStrings.txt") != INVALID_FILE_ATTRIBUTES)
        record("LOOSE\n");
    HANDLE save = CreateFileA("C:\\fixture.sav", GENERIC_READ | GENERIC_WRITE, 0, 0, OPEN_ALWAYS, 0, 0);
    if (save != INVALID_HANDLE_VALUE) {
        char value = 0;
        DWORD bytes;
        if (ReadFile(save, &value, 1, &bytes, 0) && bytes == 1 && value == 'S')
            record("RESUME\n");
        else if (WriteFile(save, "S", 1, &bytes, 0) && bytes == 1)
            record("NEW\n");
        CloseHandle(save);
    }
    WNDCLASSA cls = {0};
    cls.lpfnWndProc = window;
    cls.hInstance = GetModuleHandleA(0);
    cls.lpszClassName = "OchaDirectDraw";
    RegisterClassA(&cls);
    HWND hwnd = CreateWindowA(cls.lpszClassName, "Ocha", WS_POPUP | WS_VISIBLE,
                              0, 0, 800, 600, 0, 0, cls.hInstance, 0);
    LPDIRECTDRAW dd;
    LPDIRECTDRAWSURFACE surface;
    DDSURFACEDESC desc = {0};
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS;
    desc.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
    DDBLTFX fx = {0};
    fx.dwSize = sizeof(fx);
    fx.dwFillColor = 0x228866;
    if (!hwnd || FAILED(DirectDrawCreate(0, &dd, 0)) ||
        FAILED(IDirectDraw_SetCooperativeLevel(dd, hwnd, DDSCL_NORMAL)) ||
        FAILED(IDirectDraw_CreateSurface(dd, &desc, &surface, 0)) ||
        FAILED(IDirectDrawSurface_Blt(surface, 0, 0, 0, DDBLT_COLORFILL | DDBLT_WAIT, &fx))) {
        record("DRAW_FAILED\n");
        ExitProcess(1);
    }
    record("DRAW\n");
#ifdef OCHA_FEX_DIRECT
    // Check sustained synchronous calls and direct access to the primary
    // surface. The device harness reads the resulting pixels through EGL.
    // A second window must not capture input intended for the main one.
    cls.lpfnWndProc = DefWindowProcA;
    cls.lpszClassName = "OchaHidden";
    RegisterClassA(&cls);
    HWND helper = CreateWindowA(cls.lpszClassName, "Hidden", 0, 0, 0, 1, 1,
                                0, 0, cls.hInstance, 0);
    SetWindowLongA(hwnd, GWL_USERDATA, 100);
    SetWindowLongA(helper, GWL_USERDATA, 200);
    if (!helper || helper == hwnd || GetWindowLongA(hwnd, GWL_USERDATA) != 100)
        ExitProcess(7);
    HMODULE gdi = LoadLibraryA("GDI42.dll");
    HMODULE mm = LoadLibraryA("winmm.dll");
    DWORD (WINAPI *clock_ms)(void) = (DWORD (WINAPI *)(void))GetProcAddress(mm, "timeGetTime");
    if (!gdi || !GetProcAddress(gdi, "TextOutA") || !clock_ms ||
        (DWORD)(clock_ms() - GetTickCount() + 1000) > 2000)
        ExitProcess(4);
    RECT rect = {10, 10, 20, 20};
    POINT inside = {12, 15}, edge = {12, 20};
    if (!PtInRect(&rect, inside) || PtInRect(&rect, edge)) ExitProcess(6);
    WCHAR wide[2];
    char str[3];
    if (MultiByteToWideChar(936, 0, "\xd6\xd0", -1, wide, 2) != 2 || wide[0] != 0x4e2d ||
        WideCharToMultiByte(936, 0, wide, -1, str, 3, 0, 0) != 3 ||
        (BYTE)str[0] != 0xd6 || (BYTE)str[1] != 0xd0 || str[2])
        ExitProcess(5);
    record("DLLS_AND_TEXT\n");
    DWORD slot = TlsAlloc();
    if (slot == TLS_OUT_OF_INDEXES || !TlsSetValue(slot, &cls)) ExitProcess(14);
    SetLastError(123);
    if (GetLastError() != 123 || TlsGetValue(slot) != &cls || GetLastError() != 0 ||
        !TlsFree(slot) || TlsGetValue(slot) || GetLastError() != ERROR_INVALID_PARAMETER)
        ExitProcess(15);
    record("TLS\n");
    DWORD begin = GetTickCount();
    for (DWORD i = 0; i < 100000; ++i)
        if (GetACP() != 936) ExitProcess(2);
    char duration[64];
    wsprintfA(duration, "100000 CALLS %u ms\n", GetTickCount() - begin);
    record(duration);
    DDSURFACEDESC pixels = {0};
    pixels.dwSize = sizeof(pixels);
    if (FAILED(IDirectDrawSurface_Lock(surface, 0, &pixels, DDLOCK_WAIT, 0)) ||
        pixels.dwWidth != 800 || pixels.dwHeight != 600 || pixels.lPitch != 3200 ||
        pixels.ddpfPixelFormat.dwRBitMask != 255) ExitProcess(3);
    DWORD *rgba = pixels.lpSurface;
    for (DWORD y=0; y<600; ++y)
        for (DWORD x=0; x<800; ++x)
            rgba[y*800+x] = x<200 ? 0x112233 : 0x3439ce;
    if (FAILED(IDirectDrawSurface_Unlock(surface, pixels.lpSurface))) ExitProcess(4);
    record("UNLOCK\n");
    testD3D(dd, surface);
#endif
    SetTimer(hwnd, 1, 45000, 0);
    MSG event;
    while (GetMessageA(&event, 0, 0, 0) > 0) DispatchMessageA(&event);
    IDirectDrawSurface_Release(surface);
    IDirectDraw_Release(dd);
    ExitProcess(0);
}
