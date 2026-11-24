/* shtool: regenerate a precompiled-library shader source from saved D3D9 bytecode.
   shtool <in.dxbc> <out.metal> <entry name>   (default variant: 2D samplers, no shadow compare, no points) */
#include "../runtime/d3d9_shader.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(int argc, char **argv) {
    if (argc != 4) { fprintf(stderr, "usage: shtool in.dxbc out.metal name\n"); return 2; }
    FILE *f = fopen(argv[1], "rb"); if (!f) { perror(argv[1]); return 1; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint32_t *tok = malloc(n); if (fread(tok, 1, n, f) != (size_t)n) return 1; fclose(f);
    shader_key k; memset(&k, 0, sizeof k); memset(k.attr_slot, -1, sizeof k.attr_slot);
    for (int i = 0; i < 16; i++) k.samp_kind[i] = 2;
    snprintf(k.fname, sizeof k.fname, "%s", argv[3]);
    char err[256] = ""; char *src = shader_to_msl(tok, n / 4, &k, 0, err, sizeof err);
    if (err[0]) fprintf(stderr, "%s: %s\n", argv[3], err);
    if (!src) return 1;
    FILE *o = fopen(argv[2], "w"); fputs(src, o); fclose(o);
    return 0;
}
