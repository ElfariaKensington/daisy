/* What the shared Direct3D 9 / DirectSound code (runtime/, built here with DAISY_W64) needs from a 64-bit program:
   method bodies by name, memory below 4 GB for its own objects, vtables of typed entry points, the window's layer. */
#include "w64.h"
#import <Cocoa/Cocoa.h>
#import <QuartzCore/QuartzCore.h>
#include <mach-o/getsect.h>
#include <mach-o/ldsyms.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include "d9compat.h"
typedef pe2_fn d9_fn;
void *w64_native_fn(const char *dll, const char *name);
void *w64_proc_or_missing(const char *dll, const char *name);
NSView *w64_view(void *h);
void w64_client_size(void *p, int *a, int *b);

static uint64_t no_body(const uint64_t *a) { (void)a; return 0x80004001u; /* E_NOTIMPL */ }
d9_fn d9_find(const char *dll, const char *name) {
    unsigned long n; const d9_body *r = (void *)getsectiondata((void *)&_mh_execute_header, "__DATA", "d9body", &n);
    for (unsigned long i = 0; r && i < n / sizeof *r; i++) if (!strcmp(r[i].dll, dll) && !strcmp(r[i].name, name)) return r[i].fn;
    fprintf(stderr, "w64: MISSING %s!%s called\n", dll, name);
    return no_body;
}

/* below 4 GB: the shared code keeps its own objects in 32-bit fields. A bump arena, never freed (objects are
   32 bytes; a game that makes a million of them uses 32 MB). */
static pthread_mutex_t g_lom = PTHREAD_MUTEX_INITIALIZER; static uint8_t *g_lop, *g_loe;
static uint64_t g_lohint = 0x30000000ull;
void *lo_alloc(uint32_t size, int zero) {
    (void)zero; size = (size + 15) & ~15u; pthread_mutex_lock(&g_lom);
    if (!g_lop || g_lop + size > g_loe) {
        size_t chunk = size > (16u << 20) ? size : 16u << 20; uint8_t *m = MAP_FAILED;
        for (; g_lohint + chunk < 0xff000000ull; g_lohint += chunk) {
            m = mmap((void *)g_lohint, chunk, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);
            if (m != MAP_FAILED && (uint64_t)m + chunk <= 0xffffffffull) break;
            if (m != MAP_FAILED) munmap(m, chunk); m = MAP_FAILED; }
        if (m == MAP_FAILED) { fprintf(stderr, "w64: d3d9: no memory left below 4 GB for objects\n"); abort(); }
        g_lohint += chunk; g_lop = m; g_loe = m + chunk; }
    void *r = g_lop; g_lop += size; pthread_mutex_unlock(&g_lom); return r; /* mmap memory is already zero */ }
uint32_t d9_lo32(const void *p) { if ((uint64_t)(uintptr_t)p > 0xffffffffull) { fprintf(stderr, "w64: d3d9: object %p above 4 GB\n", p); abort(); } return (uint32_t)(uintptr_t)p; }
char *lo_strdup(const char *s) { size_t n = strlen(s) + 1; return memcpy(lo_alloc((uint32_t)n, 1), s, n); }
gp pages_alloc(uint32_t size) { void *m = mmap(0, size, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0); return m == MAP_FAILED ? 0 : (gp)(uintptr_t)m; }
void pages_free(gp addr, uint32_t size) { if (addr) munmap((void *)(uintptr_t)addr, size); }

uint32_t com_vtable(const char *iface, const char *const *methods, uint32_t n) {
    char dll[96]; snprintf(dll, sizeof dll, "%s.dll", iface);
    uint64_t *vt = lo_alloc(8 * n, 1);
    for (uint32_t i = 0; i < n; i++) vt[i] = (uint64_t)(uintptr_t)w64_proc_or_missing(dll, methods[i]);
    return d9_lo32(vt);
}
void *com_new(uint32_t vtbl, uint32_t size) {
    uint32_t *o = lo_alloc(size < 24 ? 24 : size + 8, 1);
    o[0] = vtbl; o[CO_REF] = 1;     /* o[1] stays 0: the vtable pointer is 64 bits */
    return o;
}

CAMetalLayer *pe2_window_layer(gp h) {
    NSView *v = w64_view((void *)(uintptr_t)h); if (!v) return nil;
    CAMetalLayer *ly = [CAMetalLayer layer];
    void (^at)(void) = ^{ ly.frame = v.bounds; ly.autoresizingMask = kCALayerWidthSizable | kCALayerHeightSizable;
        [CATransaction begin]; [CATransaction setDisableActions:YES]; v.layer = ly; v.wantsLayer = YES; [CATransaction commit]; };
    if (pthread_main_np()) at(); else dispatch_sync(dispatch_get_main_queue(), at);
    return ly;
}
void pe2_window_size(gp h, int *cw, int *ch) { *cw = 800; *ch = 600; if (h && w64_view((void *)(uintptr_t)h)) w64_client_size((void *)(uintptr_t)h, cw, ch); if (*cw <= 0) *cw = 800; if (*ch <= 0) *ch = 600; }
void pe2_set_mode(gp h, int w, int hh) { (void)h; (void)w; (void)hh; }  /* fullscreen is the window's size on the Mac */
void pe2_pump_events(void) {}            /* the program's own message loop pumps on 64-bit */
void pe2_autoclick_frame(uint64_t f) { (void)f; }

typedef WINAPI64 uint64_t (*cb4)(uint64_t, uint64_t, uint64_t, uint64_t);
void d9_callback4(gp fn, gp a, gp b, gp c, gp d) { ((cb4)(uintptr_t)fn)(a, b, c, d); }
uint64_t pe2_set_event_native(gp h) { static WINAPI64 int (*se)(void *); if (!se) se = w64_native_fn("KERNEL32.dll", "SetEvent"); return h && se ? se((void *)(uintptr_t)h) : 0; }
