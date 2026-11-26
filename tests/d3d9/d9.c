/* 64-bit Direct3D 9 test program (Windows x86_64). Each line it prints is one named check (8 in all); the last line is the count.
   1. Direct3DCreate9 gives an adapter that reports a HAL device.
   2. CreateDevice on a real window, windowed, with a depth buffer.
   3. Clear to a known colour, read the back buffer back through GetRenderTargetData: centre pixel = that colour.
   4. A pre-transformed (XYZRHW | DIFFUSE) triangle by DrawPrimitiveUP covers the centre: centre pixel = vertex colour,
      a corner stays the clear colour.
   5. The same triangle from a vertex buffer (CreateVertexBuffer, Lock, SetStreamSource, DrawPrimitive).
   6. A Shader Model 2 pixel shader (mov oC0, c0) draws its constant colour over the same triangle.
   7. Present succeeds.
   Negative control: with no 64-bit Direct3D 9 the program prints "FAIL create" and stops. */
#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <stdio.h>

typedef struct { float x, y, z, rhw; DWORD c; } V;
static int fails, passes;
#define NCHECK 8
static void check(const char *name, int ok, unsigned got) { printf("%s %s (0x%08x)\n", ok ? "ok  " : "FAIL", name, got); if (ok) passes++; else fails++; }

static unsigned pixel(IDirect3DDevice9 *d, IDirect3DSurface9 *rt, IDirect3DSurface9 *sys, int x, int y) {
    D3DLOCKED_RECT lr;
    if (FAILED(IDirect3DDevice9_GetRenderTargetData(d, rt, sys))) return 0xdeadbeef;
    if (FAILED(IDirect3DSurface9_LockRect(sys, &lr, NULL, D3DLOCK_READONLY))) return 0xdeadbee0;
    unsigned v = ((unsigned *)((char *)lr.pBits + y * lr.Pitch))[x] & 0x00ffffff;
    IDirect3DSurface9_UnlockRect(sys);
    return v;
}

int main(void) {
    WNDCLASSA wc = {0}; wc.lpfnWndProc = DefWindowProcA; wc.hInstance = GetModuleHandleA(NULL); wc.lpszClassName = "d9";
    RegisterClassA(&wc);
    HWND w = CreateWindowA("d9", "d9", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 256, 256, NULL, NULL, wc.hInstance, NULL);

    IDirect3D9 *d3 = Direct3DCreate9(D3D_SDK_VERSION);
    if (!d3) { printf("FAIL create\n0 of %d\n", NCHECK); return 1; }
    D3DCAPS9 caps; HRESULT hr = IDirect3D9_GetDeviceCaps(d3, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, &caps);
    check("adapter reports a HAL device", hr == D3D_OK, (unsigned)hr);

    D3DPRESENT_PARAMETERS pp = {0};
    pp.Windowed = TRUE; pp.SwapEffect = D3DSWAPEFFECT_DISCARD; pp.BackBufferFormat = D3DFMT_X8R8G8B8;
    pp.BackBufferWidth = 128; pp.BackBufferHeight = 128; pp.hDeviceWindow = w;
    pp.EnableAutoDepthStencil = TRUE; pp.AutoDepthStencilFormat = D3DFMT_D24S8;
    IDirect3DDevice9 *d = NULL;
    hr = IDirect3D9_CreateDevice(d3, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, w, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &d);
    check("CreateDevice", hr == D3D_OK && d, (unsigned)hr);
    if (!d) { printf("%d of %d\n", passes, NCHECK); return 1; }

    IDirect3DSurface9 *rt = NULL, *sys = NULL;
    IDirect3DDevice9_GetRenderTarget(d, 0, &rt);
    IDirect3DDevice9_CreateOffscreenPlainSurface(d, 128, 128, D3DFMT_X8R8G8B8, D3DPOOL_SYSTEMMEM, &sys, NULL);

    IDirect3DDevice9_Clear(d, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0x00203040, 1.0f, 0);
    unsigned c = pixel(d, rt, sys, 64, 64);
    check("clear colour read back", c == 0x203040, c);

    V tri[3] = {{64, 4, 0.5f, 1, 0xffff0000}, {124, 124, 0.5f, 1, 0xffff0000}, {4, 124, 0.5f, 1, 0xffff0000}};
    IDirect3DDevice9_SetRenderState(d, D3DRS_LIGHTING, FALSE);
    IDirect3DDevice9_SetRenderState(d, D3DRS_CULLMODE, D3DCULL_NONE);
    IDirect3DDevice9_SetFVF(d, D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
    IDirect3DDevice9_BeginScene(d);
    IDirect3DDevice9_DrawPrimitiveUP(d, D3DPT_TRIANGLELIST, 1, tri, sizeof(V));
    IDirect3DDevice9_EndScene(d);
    unsigned in = pixel(d, rt, sys, 64, 80), out = pixel(d, rt, sys, 2, 2);
    check("DrawPrimitiveUP triangle covers the centre", in == 0xff0000, in);
    check("corner keeps the clear colour", out == 0x203040, out);

    IDirect3DVertexBuffer9 *vb = NULL; void *p = NULL;
    IDirect3DDevice9_Clear(d, 0, NULL, D3DCLEAR_TARGET, 0x00203040, 1.0f, 0);
    for (int i = 0; i < 3; i++) tri[i].c = 0xff00ff00;
    hr = IDirect3DDevice9_CreateVertexBuffer(d, sizeof tri, D3DUSAGE_WRITEONLY, D3DFVF_XYZRHW | D3DFVF_DIFFUSE, D3DPOOL_DEFAULT, &vb, NULL);
    if (vb && SUCCEEDED(IDirect3DVertexBuffer9_Lock(vb, 0, 0, &p, 0))) { memcpy(p, tri, sizeof tri); IDirect3DVertexBuffer9_Unlock(vb); }
    IDirect3DDevice9_SetStreamSource(d, 0, vb, 0, sizeof(V));
    IDirect3DDevice9_BeginScene(d);
    IDirect3DDevice9_DrawPrimitive(d, D3DPT_TRIANGLELIST, 0, 1);
    IDirect3DDevice9_EndScene(d);
    in = pixel(d, rt, sys, 64, 80);
    check("vertex buffer triangle", vb && in == 0x00ff00, in);

    static const DWORD ps_mov[] = {0xFFFF0200, 0x02000001, 0x800F0800, 0xA0E40000, 0x0000FFFF};   /* ps_2_0: mov oC0, c0 */
    IDirect3DPixelShader9 *psh = NULL; float blue[4] = {0, 0, 1, 1};
    hr = IDirect3DDevice9_CreatePixelShader(d, ps_mov, &psh);
    IDirect3DDevice9_SetPixelShader(d, psh); IDirect3DDevice9_SetPixelShaderConstantF(d, 0, blue, 1);
    IDirect3DDevice9_BeginScene(d);
    IDirect3DDevice9_DrawPrimitive(d, D3DPT_TRIANGLELIST, 0, 1);
    IDirect3DDevice9_EndScene(d);
    IDirect3DDevice9_SetPixelShader(d, NULL);
    in = pixel(d, rt, sys, 64, 80);
    check("pixel shader draws its constant colour", hr == D3D_OK && in == 0x0000ff, in);

    hr = IDirect3DDevice9_Present(d, NULL, NULL, NULL, NULL);
    check("Present", hr == D3D_OK, (unsigned)hr);
    printf("%d of %d\n", passes, NCHECK);
    return fails != 0;
}
