/* Runs Microsoft's 64-bit d3dcompiler_47.dll natively: compile.c <file.hlsl> <outdir> entry:target ... */
#include "../../w64/w64.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
extern const w64_mod vcrt_mod, dxc_mod;
typedef struct blob { struct { void *qi; WINAPI64 uint32_t (*add)(struct blob *), (*rel)(struct blob *); WINAPI64 void *(*ptr)(struct blob *); WINAPI64 uint64_t (*size)(struct blob *); } *v; } blob;
int main(int c, char **v) {
    w64_init(); if (w64_load(&vcrt_mod) || w64_load(&dxc_mod)) return 1;
    WINAPI64 int (*comp)(const void *, uint64_t, const char *, const void *, void *, const char *, const char *, uint32_t, uint32_t, blob **, blob **) = w64_export(&dxc_mod, "D3DCompile");
    WINAPI64 int (*dis)(const void *, uint64_t, uint32_t, const char *, blob **) = w64_export(&dxc_mod, "D3DDisassemble");
    FILE *f = fopen(v[1], "rb"); static char s[1 << 20]; size_t n = fread(s, 1, sizeof s, f); fclose(f); int bad = 0;
    for (int i = 3; i < c; i++) { char e[64], t[16], p[512]; sscanf(v[i], "%63[^:]:%15s", e, t); blob *b = 0, *er = 0, *d = 0;
        int hr = comp(s, n, v[1], 0, 0, e, t, 0, 0, &b, &er);
        if (hr || !b) { bad++; printf("FAIL %s %08x %s\n", v[i], hr, er ? (char *)er->v->ptr(er) : ""); continue; }
        snprintf(p, 512, "%s/%s.dxbc", v[2], e); f = fopen(p, "wb"); fwrite(b->v->ptr(b), 1, b->v->size(b), f); fclose(f);
        if (dis && !dis(b->v->ptr(b), b->v->size(b), 0, 0, &d)) { snprintf(p, 512, "%s/%s.asm", v[2], e); f = fopen(p, "wb"); fwrite(d->v->ptr(d), 1, strlen(d->v->ptr(d)), f); fclose(f); } else printf("no disassembly %s\n", e);
        printf("ok   %s %llu bytes\n", v[i], b->v->size(b)); }
    /* control: broken source must be refused with the compiler's own message */
    blob *b = 0, *er = 0; int hr = comp("float4 f() : SV_Target { return nope; }", 39, "x", 0, 0, "f", "ps_5_0", 0, 0, &b, &er); printf("%s control: bad source refused (%08x %.60s)\n", hr && er ? "ok  " : "FAIL", hr, er ? (char *)er->v->ptr(er) : ""); return bad; }
