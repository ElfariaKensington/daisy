/* Direct3D 11 tessellation and a geometry shader that makes quads from points. Each stage has its own b0 (and the domain
   shader its own t0) holding different numbers, so a stage reading another stage's constants shows in the pixels. */
#define COBJMACROS
#define INITGUID
#include <d3d11.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static ID3D11Device *D; static ID3D11DeviceContext *X; static int fails;
static void ok(const char *w, int c, double a, double b) { printf("%s  %s (%.6g, %.6g)\n", c ? "ok  " : "FAIL", w, a, b); fflush(stdout); fails += !c; }
static void *code(const char *n, SIZE_T *z) { char p[64]; sprintf(p, "%s.dxbc", n); FILE *f = fopen(p, "rb"); if (!f) { printf("no %s\n", p); exit(1); } fseek(f, 0, 2); *z = ftell(f); fseek(f, 0, 0); void *b = malloc(*z); fread(b, 1, *z, f); fclose(f); return b; }
static ID3D11Buffer *buf(UINT n, UINT bind, const void *init) { D3D11_BUFFER_DESC d = {n, D3D11_USAGE_DEFAULT, bind, 0, 0, 0}; D3D11_SUBRESOURCE_DATA s = {init, 0, 0}; ID3D11Buffer *b = 0; ID3D11Device_CreateBuffer(D, &d, &s, &b); return b; }
static ID3D11Buffer *cb4(float a, float b, float c, float d) { float v[4] = {a, b, c, d}; return buf(16, D3D11_BIND_CONSTANT_BUFFER, v); }
#define N 64
static float px[N][N][4];
static ID3D11Texture2D *tex(UINT w, UINT h, DXGI_FORMAT f, UINT bind, const void *init, UINT pitch) { D3D11_TEXTURE2D_DESC d = {w, h, 1, 1, f, {1, 0}, D3D11_USAGE_DEFAULT, bind, 0, 0}; D3D11_SUBRESOURCE_DATA s = {init, pitch, 0}; ID3D11Texture2D *t = 0; ID3D11Device_CreateTexture2D(D, &d, init ? &s : 0, &t); return t; }
static void readpx(ID3D11Texture2D *t) { D3D11_TEXTURE2D_DESC d; ID3D11Texture2D_GetDesc(t, &d); d.Usage = D3D11_USAGE_STAGING; d.BindFlags = 0; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ; ID3D11Texture2D *s; ID3D11Device_CreateTexture2D(D, &d, 0, &s); ID3D11DeviceContext_CopyResource(X, (ID3D11Resource *)s, (ID3D11Resource *)t);
    D3D11_MAPPED_SUBRESOURCE m; ID3D11DeviceContext_Map(X, (ID3D11Resource *)s, 0, D3D11_MAP_READ, 0, &m); for (int y = 0; y < N; y++) memcpy(px[y], (char *)m.pData + y * m.RowPitch, N * 16); ID3D11DeviceContext_Unmap(X, (ID3D11Resource *)s, 0); }
static int is(int x, int y, float r, float g, float b, float a) { float *p = px[y][x]; return p[0] == r && p[1] == g && p[2] == b && p[3] == a; }
int main(void) {
    D3D_FEATURE_LEVEL fl; ok("create device", !D3D11CreateDevice(0, D3D_DRIVER_TYPE_HARDWARE, 0, 0, 0, 0, D3D11_SDK_VERSION, &D, &fl, &X), fl, 0); if (!D) return 1;
    ID3D11Texture2D *rt = tex(N, N, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_RENDER_TARGET, 0, 0); ID3D11RenderTargetView *rv; ID3D11Device_CreateRenderTargetView(D, (ID3D11Resource *)rt, 0, &rv);
    D3D11_VIEWPORT vp = {0, 0, N, N, 0, 1}; ID3D11DeviceContext_RSSetViewports(X, 1, &vp); ID3D11DeviceContext_OMSetRenderTargets(X, 1, &rv, 0);
    D3D11_RASTERIZER_DESC rd = {D3D11_FILL_SOLID, D3D11_CULL_NONE, 0, 0, 0, 0, 1, 0, 0, 0}; ID3D11RasterizerState *rs; ID3D11Device_CreateRasterizerState(D, &rd, &rs); ID3D11DeviceContext_RSSetState(X, rs);
    SIZE_T z; void *b; ID3D11VertexShader *vt, *vg; ID3D11HullShader *ht; ID3D11DomainShader *dt; ID3D11GeometryShader *gt; ID3D11PixelShader *pt;
    b = code("vs_t", &z); ID3D11Device_CreateVertexShader(D, b, z, 0, &vt); void *vtb = b; SIZE_T vtz = z;
    b = code("hs_t", &z); ID3D11Device_CreateHullShader(D, b, z, 0, &ht); b = code("ds_t", &z); ID3D11Device_CreateDomainShader(D, b, z, 0, &dt);
    b = code("ps_t", &z); ID3D11Device_CreatePixelShader(D, b, z, 0, &pt); b = code("vs_g", &z); ID3D11Device_CreateVertexShader(D, b, z, 0, &vg); b = code("gs_t", &z); ID3D11Device_CreateGeometryShader(D, b, z, 0, &gt);
    D3D11_INPUT_ELEMENT_DESC el[] = {{"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0}}; ID3D11InputLayout *il; ID3D11Device_CreateInputLayout(D, el, 1, vtb, vtz, &il); ID3D11DeviceContext_IASetInputLayout(X, il);
    float tri[9] = {-1, -1, 0, -1, 1, 0, 1, -1, 0}, pts[6] = {-.5f, .5f, 0, .5f, -.5f, 0}; ID3D11Buffer *vb = buf(sizeof tri, D3D11_BIND_VERTEX_BUFFER, tri), *pb = buf(sizeof pts, D3D11_BIND_VERTEX_BUFFER, pts); UINT st = 12, of = 0;
    ID3D11Buffer *cv = cb4(.5f, 0, 0, 0), *ch = cb4(0, 4, 0, 0), *cd = cb4(0, 1, 0, 1), *cp = cb4(.25f, 0, 0, 0), *cg = cb4(1, 0, 1, .1f);
    float white[4] = {1, 1, 1, 1}; ID3D11Texture2D *wt = tex(1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, white, 16); ID3D11ShaderResourceView *wv; ID3D11Device_CreateShaderResourceView(D, (ID3D11Resource *)wt, 0, &wv);
    float c0[4] = {9, 9, 9, 9}; ID3D11DeviceContext_ClearRenderTargetView(X, rv, c0);
    ID3D11DeviceContext_IASetVertexBuffers(X, 0, 1, &vb, &st, &of); ID3D11DeviceContext_IASetPrimitiveTopology(X, D3D11_PRIMITIVE_TOPOLOGY_3_CONTROL_POINT_PATCHLIST);
    ID3D11DeviceContext_VSSetShader(X, vt, 0, 0); ID3D11DeviceContext_HSSetShader(X, ht, 0, 0); ID3D11DeviceContext_DSSetShader(X, dt, 0, 0); ID3D11DeviceContext_PSSetShader(X, pt, 0, 0);
    ID3D11DeviceContext_VSSetConstantBuffers(X, 0, 1, &cv); ID3D11DeviceContext_HSSetConstantBuffers(X, 0, 1, &ch); ID3D11DeviceContext_DSSetConstantBuffers(X, 0, 1, &cd); ID3D11DeviceContext_PSSetConstantBuffers(X, 0, 1, &cp); ID3D11DeviceContext_DSSetShaderResources(X, 0, 1, &wv);
    ID3D11DeviceContext_Draw(X, 3, 0); readpx(rt);
    ok("tessellated triangle: vertex b0 scales it, domain b0 and t0 color it, pixel b0 adds red", is(24, 40, .25f, 1, 0, 1), px[40][24][0], px[40][24][1]);
    ok("tessellated triangle: outside it stays cleared", is(45, 19, 9, 9, 9, 9), px[19][45][0], 0);
    ok("tessellated triangle: scaled by the vertex stage, so not drawn at full size", is(6, 58, 9, 9, 9, 9), px[58][6][0], 0);
    ID3D11DeviceContext_ClearRenderTargetView(X, rv, c0); ID3D11DeviceContext_HSSetShader(X, 0, 0, 0); ID3D11DeviceContext_DSSetShader(X, 0, 0, 0);
    ID3D11DeviceContext_IASetVertexBuffers(X, 0, 1, &pb, &st, &of); ID3D11DeviceContext_IASetPrimitiveTopology(X, D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
    ID3D11DeviceContext_VSSetShader(X, vg, 0, 0); ID3D11DeviceContext_GSSetShader(X, gt, 0, 0); ID3D11DeviceContext_GSSetConstantBuffers(X, 0, 1, &cg);
    ID3D11DeviceContext_Draw(X, 2, 0); readpx(rt);
    ok("geometry shader: a quad around the first point, colored by its own b0", is(16, 16, 1.25f, 0, 1, .1f), px[16][16][0], px[16][16][3]);
    ok("geometry shader: the quad is wider than the point", is(18, 18, 1.25f, 0, 1, .1f) && is(14, 14, 1.25f, 0, 1, .1f), px[18][18][0], px[14][14][0]);
    ok("geometry shader: second point", is(48, 48, 1.25f, 0, 1, .1f), px[48][48][0], 0);
    ok("geometry shader: nothing between the points", is(32, 32, 9, 9, 9, 9), px[32][32][0], 0);
    printf("%d failed\n", fails); return fails != 0; }
