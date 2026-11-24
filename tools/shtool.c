/* shtool: regenerate a precompiled-library shader source from saved D3D9 bytecode.
   shtool <in.dxbc> <out.metal> <entry name>   (default variant: 2D samplers, no shadow compare, no points) */
#include "../runtime/d3d9_shader.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int put(const char *path, const char *src, const char *from, const char *to) {   /* rename the entry point */
    FILE *o = fopen(path, "w"); if (!o) return 1; size_t L = from ? strlen(from) : 0;
    for (const char *p = src; *p;) if (L && !strncmp(p, from, L)) { fputs(to, o); p += L; } else fputc(*p++, o);
    fclose(o); return 0;
}
int main(int argc, char **argv) {
    if (argc != 4) { fprintf(stderr, "usage: shtool in.dxbc|in.recipe out.metal name\n"); return 2; }
    FILE *f = fopen(argv[1], "rb"); if (!f) { perror(argv[1]); return 1; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint32_t *tok = malloc(n); if (fread(tok, 1, n, f) != (size_t)n) return 1; fclose(f);
    shader_recipe *r = (void *)tok; char err[256] = "", *src;
    if (n >= (long)sizeof *r && r->magic == SHADER_RECIPE_MAGIC) {
        if (r->kind >= 2) { src = r->kind == 2 ? ff_vs_msl(&r->ff, r->link.n ? &r->link : 0) : ff_ps_msl(&r->ff); return !src || put(argv[2], src, r->kind == 2 ? "vs_main" : "ps_main", r->name); }
        snprintf(r->key.fname, sizeof r->key.fname, "%s", r->name);
        src = shader_to_msl((uint32_t *)(r + 1), r->ncode, &r->key, r->link.n ? &r->link : 0, err, sizeof err);
    } else {
        shader_key k; memset(&k, 0, sizeof k); memset(k.attr_slot, -1, sizeof k.attr_slot);
        for (int i = 0; i < 16; i++) k.samp_kind[i] = 2;
        snprintf(k.fname, sizeof k.fname, "%s", argv[3]); src = shader_to_msl(tok, n / 4, &k, 0, err, sizeof err);
    }
    if (err[0]) fprintf(stderr, "%s: %s\n", argv[3], err);
    return !src || put(argv[2], src, 0, 0);
}
