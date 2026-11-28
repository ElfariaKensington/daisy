/* Windows Imaging Component (64-bit) on ImageIO + CoreGraphics. */
#import <Foundation/Foundation.h>
#import <ImageIO/ImageIO.h>
#import <CoreGraphics/CoreGraphics.h>
#include "w64.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int w64_wide(const uint16_t *, char *, int);
int w64_hpath(const char *, char *, int);

enum { K_FACTORY = 1, K_DECODER, K_FRAME, K_CONVERTER, K_SCALER, K_CLIPPER, K_BITMAP, K_LOCK, K_FLIP };
typedef struct wic { void **vt; uint32_t refs, kind, fmt; int w, h; uint8_t *px; struct wic *parent; } wic;

static const uint8_t g_fmt_base[15] = {0x24, 0xc3, 0xdd, 0x6f, 0x03, 0x4e, 0xfe, 0x4b, 0xb1, 0x85, 0x3d, 0x77, 0x76, 0x8d, 0xc9};
static int fmt_of(const uint8_t *g) {
    if (!g || memcmp(g, g_fmt_base, 15)) return -1;
    switch (g[15]) { case 0x10: return 0; case 0x0f: return 1; case 0x0e: return 2; case 0x0c: return 3; }
    return -1;
}
static void fmt_put(uint8_t *g, int f) {
    memcpy(g, g_fmt_base, 15);
    g[15] = f == 0 ? 0x10 : f == 1 ? 0x0f : f == 2 ? 0x0e : 0x0c;
}
#define E_NOTIMPL 0x80004001u
#define E_INVALIDARG 0x80070057u
#define WINCODEC_ERR_UNSUPPORTEDPIXELFORMAT 0x88982f80u
#define WINCODEC_ERR_COMPONENTNOTFOUND 0x88982f50u

static void **g_vt[16];
static wic *wnew(int kind) { wic *o = calloc(1, sizeof *o); o->vt = g_vt[kind]; o->refs = 1; o->kind = kind; return o; }
static void wfree(wic *o) { free(o->px); free(o); }

#define M static WINAPI64
M uint32_t wic_qi(wic *o, const void *iid, void **out) { o->refs++; if (out) *out = o; return 0; }
M uint32_t wic_addref(wic *o) { return ++o->refs; }
M uint32_t wic_rel(wic *o) { uint32_t r = --o->refs; if (!r && o->kind != K_FACTORY) wfree(o); return r; }
M uint32_t wic_size(wic *o, uint32_t *w, uint32_t *h) { if (w) *w = (uint32_t)o->w; if (h) *h = (uint32_t)o->h; return 0; }
M uint32_t wic_fmt(wic *o, uint8_t *g) { fmt_put(g, (int)o->fmt); return 0; }
M uint32_t wic_res(wic *o, double *dx, double *dy) { if (dx) *dx = 96; if (dy) *dy = 96; return 0; }
M uint32_t wic_pal(wic *o, void *p) { return 0x88982f45u; }

static void put_px(const wic *o, int x, int y, uint8_t *d, int fmt) {
    const uint8_t *s = o->px + 4 * ((size_t)y * o->w + x);
    uint8_t b = s[0], g = s[1], r = s[2], al = s[3];
    if (fmt == 1 || fmt == 2 || fmt == 3) {
        if (al && al != 255) { b = (uint8_t)(b * 255 / al); g = (uint8_t)(g * 255 / al); r = (uint8_t)(r * 255 / al); }
    }
    d[0] = b; d[1] = g; d[2] = r;
    if (fmt != 3) d[3] = fmt == 2 ? 255 : al;
}

M uint32_t wic_copy(wic *o, const int32_t *rc, uint32_t stride, uint32_t size, uint8_t *buf) {
    int32_t r[4] = {0, 0, o->w, o->h};
    if (rc) memcpy(r, rc, 16);
    if (r[0] < 0 || r[1] < 0 || r[2] < 0 || r[3] < 0 || r[0] + r[2] > o->w || r[1] + r[3] > o->h) return E_INVALIDARG;
    int bpp = o->fmt == 3 ? 3 : 4;
    if (stride < (uint32_t)(r[2] * bpp) || (r[3] && (uint64_t)stride * (r[3] - 1) + r[2] * bpp > size)) return E_INVALIDARG;
    for (int y = 0; y < r[3]; y++)
        for (int x = 0; x < r[2]; x++)
            put_px(o, r[0] + x, r[1] + y, buf + (size_t)y * stride + x * bpp, (int)o->fmt);
    return 0;
}

static uint8_t *pixels_of(wic *s, int *w, int *h) {
    if (!s || s->kind < K_DECODER || s->kind == K_LOCK || !s->px) return 0;
    *w = s->w; *h = s->h;
    uint8_t *p = malloc(4 * (size_t)s->w * s->h + 4);
    memcpy(p, s->px, 4 * (size_t)s->w * s->h);
    return p;
}

M uint32_t wic_fail(wic *o) { return WINCODEC_ERR_COMPONENTNOTFOUND; }
M uint32_t wic_fail_out(wic *o, void **p) { if (p) *p = 0; return WINCODEC_ERR_COMPONENTNOTFOUND; }
M uint32_t wic_cc(wic *o, uint32_t c, void **cc, uint32_t *n) { if (n) *n = 0; return 0; }
M uint32_t wic_nothumb(wic *o, void **p) { if (p) *p = 0; return 0x88982f44u; }
M uint32_t wic_nometa(wic *o, void **p) { if (p) *p = 0; return 0x88982f90u; }

M uint32_t dec_cap(wic *o, void *s, uint32_t *c) { if (c) *c = 2; return 0; }
M uint32_t dec_init(wic *o, void *s, uint32_t f) { return 0; }
M uint32_t dec_fmt(wic *o, void *g) { memset(g, 0, 16); return 0; }
M uint32_t dec_cnt(wic *o, uint32_t *n) { if (n) *n = 1; return 0; }
M uint32_t dec_frame(wic *d, uint32_t idx, wic **out) {
    if (idx != 0) return E_INVALIDARG;
    wic *f = wnew(K_FRAME); f->w = d->w; f->h = d->h; f->fmt = 0;
    f->px = malloc(4 * (size_t)d->w * d->h + 4);
    memcpy(f->px, d->px, 4 * (size_t)d->w * d->h);
    *out = f; return 0;
}

M uint32_t conv_init(wic *o, wic *src, const uint8_t *fmt, uint32_t dither, void *pal, double thresh, uint32_t ptype) {
    int f = fmt_of(fmt);
    if (f < 0) return WINCODEC_ERR_UNSUPPORTEDPIXELFORMAT;
    free(o->px); o->px = pixels_of(src, &o->w, &o->h);
    if (!o->px) return E_INVALIDARG;
    o->fmt = (uint32_t)f; return 0;
}
M uint32_t conv_can(wic *o, const uint8_t *a, const uint8_t *b, int *ok) {
    if (ok) *ok = fmt_of(a) >= 0 && fmt_of(b) >= 0;
    return 0;
}

M uint32_t scale_init(wic *o, wic *src, uint32_t uw, uint32_t uh, uint32_t mode) {
    int sw, sh; uint8_t *s = pixels_of(src, &sw, &sh);
    if (!s || !uw || !uh) { free(s); return E_INVALIDARG; }
    int w = (int)uw, h = (int)uh; uint8_t *d = calloc(4 * (size_t)w * h + 4, 1);
    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
    uint32_t bi = kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little;
    CGContextRef sc = CGBitmapContextCreate(s, sw, sh, 8, 4 * sw, cs, bi);
    CGContextRef dc = CGBitmapContextCreate(d, w, h, 8, 4 * w, cs, bi);
    CGImageRef im = CGBitmapContextCreateImage(sc);
    CGContextSetInterpolationQuality(dc, mode == 0 ? kCGInterpolationNone : kCGInterpolationHigh);
    CGContextDrawImage(dc, CGRectMake(0, 0, w, h), im);
    CGImageRelease(im); CGContextRelease(sc); CGContextRelease(dc); CGColorSpaceRelease(cs); free(s);
    free(o->px); o->px = d; o->w = w; o->h = h; o->fmt = 0; return 0;
}

M uint32_t clip_init(wic *o, wic *src, const int32_t *r) {
    int sw, sh; uint8_t *s = pixels_of(src, &sw, &sh);
    if (!s || !r || r[0] < 0 || r[1] < 0 || r[2] <= 0 || r[3] <= 0 || r[0] + r[2] > sw || r[1] + r[3] > sh) { free(s); return E_INVALIDARG; }
    uint8_t *d = malloc(4 * (size_t)r[2] * r[3]);
    for (int y = 0; y < r[3]; y++) memcpy(d + 4 * (size_t)y * r[2], s + 4 * ((size_t)(r[1] + y) * sw + r[0]), 4 * (size_t)r[2]);
    free(s); free(o->px); o->px = d; o->w = r[2]; o->h = r[3]; o->fmt = 0; return 0;
}

M uint32_t flip_init(wic *o, wic *src, uint32_t op) {
    int sw, sh; uint8_t *s = pixels_of(src, &sw, &sh);
    if (!s) return E_INVALIDARG;
    int rot = op & 3, w = rot & 1 ? sh : sw, h = rot & 1 ? sw : sh;
    uint32_t *d = malloc(4 * (size_t)w * h), *srcp = (uint32_t *)s;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        int X = op & 8 ? w - 1 - x : x, Y = op & 16 ? h - 1 - y : y, sx, sy;
        switch (rot) { case 1: sx = Y; sy = sh - 1 - X; break; case 2: sx = sw - 1 - X; sy = sh - 1 - Y; break; case 3: sx = sw - 1 - Y; sy = X; break; default: sx = X; sy = Y; }
        d[(size_t)y * w + x] = srcp[(size_t)sy * sw + sx];
    }
    free(s); free(o->px); o->px = (uint8_t *)d; o->w = w; o->h = h; o->fmt = 0; return 0;
}

M uint32_t bmp_lock(wic *o, const void *rc, uint32_t fl, wic **out) {
    wic *l = wnew(K_LOCK); l->w = o->w; l->h = o->h; l->fmt = o->fmt; l->parent = o; o->refs++; *out = l; return 0;
}
M uint32_t bmp_pal(wic *o, void *p) { return 0; }
M uint32_t bmp_res(wic *o, double a, double b) { return 0; }
M uint32_t lock_rel(wic *o) { uint32_t r = --o->refs; if (!r) { if (--o->parent->refs == 0) wfree(o->parent); free(o); } return r; }
M uint32_t lock_stride(wic *o, uint32_t *s) { *s = 4 * (uint32_t)o->w; return 0; }
M uint32_t lock_data(wic *o, uint32_t *sz, uint8_t **ptr) { wic *p = o->parent; *sz = 4 * (uint32_t)p->w * (uint32_t)p->h; *ptr = p->px; return 0; }

static wic *bitmap_new(int w, int h, int fmt) {
    wic *b = wnew(K_BITMAP); b->w = w; b->h = h; b->fmt = (uint32_t)fmt;
    b->px = calloc(4 * (size_t)w * h + 4, 1); return b;
}

static uint32_t decode(const uint8_t *data, size_t n, wic **out) {
    CFDataRef d = CFDataCreate(0, data, (CFIndex)n);
    CGImageSourceRef src = CGImageSourceCreateWithData(d, 0); CFRelease(d);
    CGImageRef im = src ? CGImageSourceCreateImageAtIndex(src, 0, 0) : 0; if (src) CFRelease(src);
    if (!im) { *out = 0; return 0x88982f61u; }
    int w = (int)CGImageGetWidth(im), h = (int)CGImageGetHeight(im);
    wic *o = wnew(K_DECODER); o->w = w; o->h = h; o->px = calloc(4 * (size_t)w * h + 4, 1);
    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
    CGContextRef c = CGBitmapContextCreate(o->px, w, h, 8, 4 * w, cs, kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little);
    CGContextDrawImage(c, CGRectMake(0, 0, w, h), im);
    CGContextRelease(c); CGColorSpaceRelease(cs); CGImageRelease(im);
    *out = o; return 0;
}

M uint32_t fac_from_file(wic *o, const uint16_t *fn, const void *v, uint32_t acc, uint32_t opt, wic **out) {
    if (out) *out = 0;
    char u[1024], h[1024];
    if (!fn || !w64_wide(fn, u, sizeof u) || !w64_hpath(u, h, sizeof h)) return E_INVALIDARG;
    @autoreleasepool {
        NSData *d = [NSData dataWithContentsOfFile:[NSString stringWithUTF8String:h]];
        if (!d) return 0x80070002u;
        return decode(d.bytes, d.length, out);
    }
}

M uint32_t fac_from_stream(wic *o, void **st, const void *v, uint32_t opt, wic **out) {
    if (out) *out = 0;
    if (!st) return E_INVALIDARG;
    void **vt = *st;
    WINAPI64 uint32_t (*rd)(void *, void *, uint32_t, uint32_t *) = vt[3];
    size_t cap = 1 << 16, len = 0; uint8_t *buf = malloc(cap), *chunk = malloc(65536);
    for (;;) {
        uint32_t got = 0, hr = rd(st, chunk, 65536, &got);
        if (got) { if (len + got > cap) { cap = (len + got) * 2; buf = realloc(buf, cap); } memcpy(buf + len, chunk, got); len += got; }
        if (hr != 0 || got < 65536 || len > (256u << 20)) break;
    }
    free(chunk);
    uint32_t r = len ? decode(buf, len, out) : E_INVALIDARG;
    free(buf); return r;
}

M uint32_t fac_conv(wic *o, wic **out) { *out = wnew(K_CONVERTER); return 0; }
M uint32_t fac_scale(wic *o, wic **out) { *out = wnew(K_SCALER); return 0; }
M uint32_t fac_clip(wic *o, wic **out) { *out = wnew(K_CLIPPER); return 0; }
M uint32_t fac_flip(wic *o, wic **out) { *out = wnew(K_FLIP); return 0; }
M uint32_t fac_bmp(wic *o, uint32_t w, uint32_t h, const uint8_t *fmt, uint32_t opt, wic **out) {
    int f = fmt_of(fmt); if (f < 0 || f == 3) return WINCODEC_ERR_UNSUPPORTEDPIXELFORMAT;
    *out = bitmap_new((int)w, (int)h, f); return 0;
}
M uint32_t fac_bmp_src(wic *o, wic *src, uint32_t opt, wic **out) {
    int w, h; uint8_t *p = pixels_of(src, &w, &h); if (!p) return E_INVALIDARG;
    wic *b = bitmap_new(w, h, 0); memcpy(b->px, p, 4 * (size_t)w * h); free(p); *out = b; return 0;
}
M uint32_t fac_bmp_mem(wic *o, uint32_t w, uint32_t h, const uint8_t *fmt, uint32_t stride, uint32_t sz, const uint8_t *buf, wic **out) {
    int f = fmt_of(fmt); if (f < 0) return WINCODEC_ERR_UNSUPPORTEDPIXELFORMAT;
    wic *b = bitmap_new((int)w, (int)h, 0); int bpp = f == 3 ? 3 : 4;
    for (int y = 0; y < (int)h; y++) for (int x = 0; x < (int)w; x++) {
        const uint8_t *q = buf + (size_t)y * stride + x * bpp;
        uint8_t *d = b->px + 4 * ((size_t)y * w + x);
        uint8_t al = f == 0 || f == 1 ? q[3] : 255;
        if (f == 1) { d[0] = (uint8_t)(q[0] * al / 255); d[1] = (uint8_t)(q[1] * al / 255); d[2] = (uint8_t)(q[2] * al / 255); }
        else { d[0] = q[0]; d[1] = q[1]; d[2] = q[2]; }
        d[3] = al;
    }
    *out = b; return 0;
}

static void **vt_dup(void *const *src, size_t n) {
    void **v = malloc(n); memcpy(v, src, n); return v;
}

void *w64_wic_create(void) {
    static wic *fac;
    if (fac) { fac->refs++; return fac; }
    static void *const f_vt[] = {
        wic_qi, wic_addref, wic_rel,
        fac_from_file, fac_from_stream, wic_fail, wic_fail, wic_fail, wic_fail, wic_fail_out,
        fac_conv, fac_scale, fac_clip, fac_flip, wic_fail_out, wic_fail_out, wic_fail_out,
        fac_bmp, fac_bmp_src, wic_fail, fac_bmp_mem, wic_fail, wic_fail, wic_fail, wic_fail, wic_fail, wic_fail, wic_fail
    };
    static void *const d_vt[] = {
        wic_qi, wic_addref, wic_rel,
        dec_cap, dec_init, dec_fmt, wic_fail_out, wic_pal, wic_nometa, wic_nothumb, wic_cc, wic_nothumb, dec_cnt, dec_frame
    };
    static void *const fr_vt[] = {
        wic_qi, wic_addref, wic_rel, wic_size, wic_fmt, wic_res, wic_pal, wic_copy, wic_nometa, wic_cc, wic_nothumb
    };
    static void *const c_vt[] = {
        wic_qi, wic_addref, wic_rel, wic_size, wic_fmt, wic_res, wic_pal, wic_copy, conv_init, conv_can
    };
    static void *const s_vt[] = {
        wic_qi, wic_addref, wic_rel, wic_size, wic_fmt, wic_res, wic_pal, wic_copy, scale_init
    };
    static void *const cl_vt[] = {
        wic_qi, wic_addref, wic_rel, wic_size, wic_fmt, wic_res, wic_pal, wic_copy, clip_init
    };
    static void *const fl_vt[] = {
        wic_qi, wic_addref, wic_rel, wic_size, wic_fmt, wic_res, wic_pal, wic_copy, flip_init
    };
    static void *const b_vt[] = {
        wic_qi, wic_addref, wic_rel, wic_size, wic_fmt, wic_res, wic_pal, wic_copy, bmp_lock, bmp_pal, bmp_res
    };
    static void *const l_vt[] = {
        wic_qi, wic_addref, lock_rel, wic_size, lock_stride, lock_data, wic_fmt
    };
    g_vt[K_FACTORY] = vt_dup(f_vt, sizeof f_vt);
    g_vt[K_DECODER] = vt_dup(d_vt, sizeof d_vt);
    g_vt[K_FRAME] = vt_dup(fr_vt, sizeof fr_vt);
    g_vt[K_CONVERTER] = vt_dup(c_vt, sizeof c_vt);
    g_vt[K_SCALER] = vt_dup(s_vt, sizeof s_vt);
    g_vt[K_CLIPPER] = vt_dup(cl_vt, sizeof cl_vt);
    g_vt[K_FLIP] = vt_dup(fl_vt, sizeof fl_vt);
    g_vt[K_BITMAP] = vt_dup(b_vt, sizeof b_vt);
    g_vt[K_LOCK] = vt_dup(l_vt, sizeof l_vt);
    fac = wnew(K_FACTORY);
    return fac;
}
