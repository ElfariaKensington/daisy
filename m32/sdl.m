/* SDL 1.2 for a rewritten 32-bit Mac program, written on today's macOS. The program's own SDL library is not used
   (it is built on 32-bit system frameworks that no longer exist); the functions it imports from it are here, with
   every structure in the 32-bit layout the program was compiled against. */
#import <Cocoa/Cocoa.h>
#import <AudioToolbox/AudioToolbox.h>
#import <AVFoundation/AVFoundation.h>
#import <QuartzCore/QuartzCore.h>
#import <ImageIO/ImageIO.h>
#include <mach/mach_time.h>
#include <pthread.h>
#include "m32.h"

/* ---- 32-bit SDL structures ---- */
#pragma pack(push, 4)
typedef struct { int16_t x, y; uint16_t w, h; } s_rect;
typedef struct { uint8_t r, g, b, unused; } s_color;
typedef struct { int32_t ncolors; uint32_t colors; } s_palette;
typedef struct { uint32_t palette; uint8_t bpp, bytes, rloss, gloss, bloss, aloss, rshift, gshift, bshift, ashift; uint32_t rmask, gmask, bmask, amask, colorkey; uint8_t alpha; } s_format;
typedef struct { uint32_t flags, format; int32_t w, h; uint16_t pitch; uint32_t pixels; int32_t offset; uint32_t hwdata; s_rect clip; uint32_t unused1, locked, map, format_version; int32_t refcount; } s_surface;
typedef struct { uint32_t flags, video_mem, vfmt; int32_t current_w, current_h; } s_videoinfo;
typedef struct { int32_t allocated; uint32_t abuf, alen; uint8_t volume; } s_chunk;
#pragma pack(pop)
_Static_assert(sizeof(s_surface) == 60 && offsetof(s_surface, pixels) == 20 && offsetof(s_format, rmask) == 16, "32-bit SDL layout");

static NSWindow *g_win; static s_surface *g_screen; static uint32_t *g_bgra; static int g_w, g_h, g_flips, g_quit;
static double g_t0; static mach_timebase_info_data_t g_tb;

static int shift_of(uint32_t m) { int s = 0; if (!m) return 0; while (!(m & 1)) { m >>= 1; s++; } return s; }
static int loss_of(uint32_t m) { int n = 0; if (!m) return 8; m >>= shift_of(m); while (m & 1) { m >>= 1; n++; } return 8 - n; }
static s_surface *new_surface(int w, int h, int depth, uint32_t rm, uint32_t gm, uint32_t bm, uint32_t am, void *pixels, int pitch) {
    s_surface *s = lo_alloc(sizeof *s, 1); s_format *f = lo_alloc(sizeof *f, 1);
    f->bpp = depth; f->bytes = (depth + 7) / 8; f->alpha = 255;
    if (depth <= 8) { s_palette *p = lo_alloc(sizeof *p, 1); p->ncolors = 256; p->colors = A32(lo_alloc(1024, 1)); f->palette = A32(p); }
    else {
        if (!rm && !gm && !bm) { if (depth == 16) { rm = 0xf800; gm = 0x07e0; bm = 0x001f; } else { rm = 0xff0000; gm = 0xff00; bm = 0xff; } }
        f->rmask = rm; f->gmask = gm; f->bmask = bm; f->amask = am; f->rshift = shift_of(rm); f->gshift = shift_of(gm); f->bshift = shift_of(bm); f->ashift = shift_of(am);
        f->rloss = loss_of(rm); f->gloss = loss_of(gm); f->bloss = loss_of(bm); f->aloss = loss_of(am);
    }
    s->format = A32(f); s->w = w; s->h = h; s->pitch = pitch ? pitch : (w * f->bytes + 3) & ~3; s->refcount = 1; s->clip = (s_rect){0, 0, w, h};
    if (pixels) { s->pixels = A32(pixels); s->flags = 0x01000000; /* SDL_PREALLOC */ } else s->pixels = A32(lo_alloc(s->pitch * h + 16, 1));
    return s;
}
static uint32_t to_bgra(const s_surface *s, const uint8_t *px) {
    const s_format *f = P(s->format);
    if (f->bytes == 1) { const s_color *c = P(((s_palette *)P(f->palette))->colors); return 0xff000000u | c[*px].r << 16 | c[*px].g << 8 | c[*px].b; }
    uint32_t v = f->bytes == 2 ? *(const uint16_t *)px : f->bytes == 3 ? (px[0] | px[1] << 8 | px[2] << 16) : *(const uint32_t *)px;
    uint32_t r = ((v & f->rmask) >> f->rshift) << f->rloss, g = ((v & f->gmask) >> f->gshift) << f->gloss, b = ((v & f->bmask) >> f->bshift) << f->bloss;
    return 0xff000000u | r << 16 | g << 8 | b;
}
static uint32_t from_rgb(const s_surface *s, uint8_t r, uint8_t g, uint8_t b) {
    const s_format *f = P(s->format);
    if (f->bytes == 1) { const s_color *c = P(((s_palette *)P(f->palette))->colors); int best = 0, bd = 1 << 30;
        for (int i = 0; i < 256; i++) { int d = (c[i].r - r) * (c[i].r - r) + (c[i].g - g) * (c[i].g - g) + (c[i].b - b) * (c[i].b - b); if (d < bd) { bd = d; best = i; } } return best; }
    return (r >> f->rloss) << f->rshift | (g >> f->gloss) << f->gshift | (b >> f->bloss) << f->bshift | f->amask;
}

/* ---- window and presentation ---- */
@interface M32View : NSView @end
@implementation M32View
- (BOOL)acceptsFirstResponder { return YES; }
- (void)keyDown:(NSEvent *)e {}
@end
@interface M32Win : NSObject <NSWindowDelegate> @end
@implementation M32Win
- (BOOL)windowShouldClose:(id)s { g_quit = 1; return NO; }
@end
static void app_init(void) {
    static int done; if (done) return; done = 1;
    [NSApplication sharedApplication]; [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular]; [NSApp finishLaunching];
    mach_timebase_info(&g_tb); g_t0 = (double)mach_absolute_time() * g_tb.numer / g_tb.denom / 1e6;
}
static void present(void) {
    if (!g_screen || !g_win) return;
    const uint8_t *px = P(g_screen->pixels); int bytes = ((s_format *)P(g_screen->format))->bytes;
    for (int y = 0; y < g_h; y++) { const uint8_t *row = px + y * g_screen->pitch; uint32_t *o = g_bgra + y * g_w; for (int x = 0; x < g_w; x++) o[x] = to_bgra(g_screen, row + x * bytes); }
    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
    CGContextRef c = CGBitmapContextCreate(g_bgra, g_w, g_h, 8, g_w * 4, cs, kCGBitmapByteOrder32Little | kCGImageAlphaNoneSkipFirst);
    CGImageRef img = CGBitmapContextCreateImage(c);
    [CATransaction begin]; [CATransaction setDisableActions:YES]; g_win.contentView.layer.contents = (id)img; [CATransaction commit];
    g_flips++;
    const char *dir = getenv("M32_SHOT_DIR"); int every = getenv("M32_SHOT_EVERY") ? atoi(getenv("M32_SHOT_EVERY")) : 100;   /* test hook: the frame as the program drew it */
    if (dir && every > 0 && g_flips % every == 0) {
        NSURL *u = [NSURL fileURLWithPath:[NSString stringWithFormat:@"%s/frame_%06d.png", dir, g_flips]];
        CGImageDestinationRef d = CGImageDestinationCreateWithURL((CFURLRef)u, CFSTR("public.png"), 1, 0); if (d) { CGImageDestinationAddImage(d, img, 0); CGImageDestinationFinalize(d); CFRelease(d); }
    }
    CGImageRelease(img); CGContextRelease(c); CGColorSpaceRelease(cs);
}

MAC(SDL_Init) { app_init(); return 0; }
MAC(SDL_InitSubSystem) { app_init(); return 0; }
MAC(SDL_QuitSubSystem) { return 0; }
MAC(SDL_Quit) { return 0; }
MAC(SDL_WasInit) { return a[0] ? a[0] : 0xffff; }
MAC(SDL_GetError) { static uint32_t e; if (!e) e = A32(lo_alloc(16, 1)); return e; }
MAC(SDL_VideoDriverName) { if (a[0] && a[1] > 6) strcpy(P(a[0]), "quartz"); return a[0]; }
MAC(SDL_GetVideoInfo) {
    static s_videoinfo *vi; app_init();
    if (!vi) { vi = lo_alloc(sizeof *vi, 1); s_surface *t = new_surface(1, 1, 32, 0, 0, 0, 0, 0, 0); vi->vfmt = t->format; NSRect r = NSScreen.mainScreen.frame; vi->current_w = r.size.width; vi->current_h = r.size.height; }
    return A32(vi);
}
MAC(SDL_ListModes) {   /* the usual 4:3 sizes, largest first, as an old display would list them */
    static uint32_t *list;
    if (!list) { static const int m[][2] = {{1600, 1200}, {1280, 960}, {1024, 768}, {800, 600}, {640, 480}, {320, 240}, {320, 200}}; list = lo_alloc(4 * 8, 1);
        for (int i = 0; i < 7; i++) { s_rect *r = lo_alloc(sizeof *r, 1); r->w = m[i][0]; r->h = m[i][1]; list[i] = A32(r); } }
    return A32(list);
}
MAC(SDL_VideoModeOK) { return a[2] ? a[2] : 32; }
MAC(SDL_SetVideoMode) {
    app_init(); int w = a[0], h = a[1], depth = a[2] ? a[2] : 32;
    if (!w || !h) { w = 640; h = 480; }
    g_w = w; g_h = h; free(g_bgra); g_bgra = malloc((size_t)w * h * 4);
    int z = w < 400 ? 3 : w < 640 ? 2 : 1;                     /* a 320-wide picture is shown three times its size */
    g_screen = new_surface(w, h, depth, 0, 0, 0, 0, 0, 0); g_screen->flags = a[3] & ~0x80000000u;   /* a window, whatever was asked */
    if (!g_win) {
        g_win = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, w * z, h * z) styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable backing:NSBackingStoreBuffered defer:NO];
        M32View *v = [[M32View alloc] initWithFrame:NSMakeRect(0, 0, w * z, h * z)]; v.wantsLayer = YES; v.layer.magnificationFilter = kCAFilterNearest; v.layer.contentsGravity = kCAGravityResize;
        g_win.contentView = v; g_win.delegate = [M32Win new]; g_win.acceptsMouseMovedEvents = YES; [g_win center];
    } else [g_win setContentSize:NSMakeSize(w * z, h * z)];
    [g_win makeKeyAndOrderFront:nil]; [g_win makeFirstResponder:g_win.contentView]; [NSApp activateIgnoringOtherApps:YES];
    return A32(g_screen);
}
MAC(SDL_GetVideoSurface) { return A32(g_screen); }
MAC(SDL_Flip) { present(); return 0; }
MAC(SDL_UpdateRect) { present(); return 0; }
MAC(SDL_UpdateRects) { present(); return 0; }
MAC(SDL_WM_SetCaption) { app_init(); if (g_win && a[0]) g_win.title = [NSString stringWithUTF8String:S(0)] ?: @""; return 0; }
MAC(SDL_WM_SetIcon) { return 0; }
MAC(SDL_WM_GrabInput) { return a[0] == 0xffffffffu ? 0 : a[0]; }
MAC(SDL_WM_ToggleFullScreen) { return 0; }
MAC(SDL_ShowCursor) { return 1; }
MAC(SDL_CreateCursor) { return A32(lo_alloc(32, 1)); }
MAC(SDL_GetCursor) { static uint32_t c; if (!c) c = A32(lo_alloc(32, 1)); return c; }
MAC(SDL_SetCursor) { return 0; }
MAC(SDL_FreeCursor) { return 0; }
MAC(SDL_WarpMouse) { return 0; }
MAC(SDL_CreateRGBSurface) { return A32(new_surface(a[1], a[2], a[3], a[4], a[5], a[6], a[7], 0, 0)); }
MAC(SDL_CreateRGBSurfaceFrom) { return A32(new_surface(a[1], a[2], a[3], a[5], a[6], a[7], a[8], P(a[0]), a[4])); }
MAC(SDL_FreeSurface) { s_surface *s = P(a[0]); if (!s || s == g_screen || --s->refcount > 0) return 0; if (!(s->flags & 0x01000000)) lo_free(P(s->pixels)); return 0; }
MAC(SDL_LockSurface) { return 0; }
MAC(SDL_UnlockSurface) { return 0; }
MAC(SDL_MapRGB) { s_surface t = {0}; t.format = a[0]; return from_rgb(&t, a[1], a[2], a[3]); }
MAC(SDL_SetColors) {
    s_surface *s = P(a[0]); s_format *f = P(s->format); if (!f->palette) return 0;
    s_color *c = P(((s_palette *)P(f->palette))->colors); int first = a[2], n = a[3]; if (first < 0 || first + n > 256) return 0;
    memcpy(c + first, P(a[1]), 4 * n); return 1;
}
MAC(SDL_SetPalette) { uint32_t b[4] = {a[0], a[2], a[3], a[4]}; return n_mac_SDL_SetColors(b); }
static int clip(const s_surface *s, const s_rect *r, int *x, int *y, int *w, int *h) {
    *x = r ? r->x : 0; *y = r ? r->y : 0; *w = r ? r->w : s->w; *h = r ? r->h : s->h;
    if (*x < 0) { *w += *x; *x = 0; } if (*y < 0) { *h += *y; *y = 0; }
    if (*x + *w > s->w) *w = s->w - *x; if (*y + *h > s->h) *h = s->h - *y;
    return *w > 0 && *h > 0;
}
MAC(SDL_FillRect) {
    s_surface *s = P(a[0]); int x, y, w, h, bytes = ((s_format *)P(s->format))->bytes; if (!clip(s, a[1] ? P(a[1]) : 0, &x, &y, &w, &h)) return 0;
    for (int j = 0; j < h; j++) { uint8_t *row = (uint8_t *)P(s->pixels) + (y + j) * s->pitch + x * bytes; for (int i = 0; i < w; i++) memcpy(row + i * bytes, &a[2], bytes); }
    return 0;
}
MAC(SDL_UpperBlit) {
    s_surface *s = P(a[0]), *d = P(a[2]); s_rect *dr = a[3] ? P(a[3]) : 0; int sx, sy, w, h; if (!clip(s, a[1] ? P(a[1]) : 0, &sx, &sy, &w, &h)) return 0;
    int dx = dr ? dr->x : 0, dy = dr ? dr->y : 0, sb = ((s_format *)P(s->format))->bytes, db = ((s_format *)P(d->format))->bytes;
    if (dx < 0) { sx -= dx; w += dx; dx = 0; } if (dy < 0) { sy -= dy; h += dy; dy = 0; }
    if (dx + w > d->w) w = d->w - dx; if (dy + h > d->h) h = d->h - dy; if (w <= 0 || h <= 0) return 0;
    int same = sb == db && (sb == 1 || !memcmp((uint8_t *)P(s->format) + 16, (uint8_t *)P(d->format) + 16, 12));
    for (int j = 0; j < h; j++) {
        const uint8_t *sp = (const uint8_t *)P(s->pixels) + (sy + j) * s->pitch + sx * sb; uint8_t *dp = (uint8_t *)P(d->pixels) + (dy + j) * d->pitch + dx * db;
        if (same) memcpy(dp, sp, (size_t)w * sb);
        else for (int i = 0; i < w; i++) { uint32_t c = to_bgra(s, sp + i * sb), v = from_rgb(d, c >> 16, c >> 8, c); memcpy(dp + i * db, &v, db); }
    }
    if (dr) { dr->w = w; dr->h = h; }
    return 0;
}
MAC(SDL_GetAppState) { return 7; }

/* ---- time ---- */
static double now_ms(void) { return (double)mach_absolute_time() * g_tb.numer / g_tb.denom / 1e6; }
MAC(SDL_GetTicks) { app_init(); return (uint32_t)(now_ms() - g_t0); }
MAC(SDL_Delay) { usleep(a[0] * 1000); return 0; }

/* ---- events: SDL 1.2 records, 20 bytes are enough for every kind used here ---- */
typedef struct { uint8_t b[24]; } s_event;
static s_event g_q[256]; static int g_qh, g_qt; static int g_mx, g_my, g_rx, g_ry, g_btn, g_mod;
static void push(const s_event *e) { int n = (g_qt + 1) % 256; if (n != g_qh) { g_q[g_qt] = *e; g_qt = n; } }
static int keysym(NSEvent *e) {
    switch (e.keyCode) { case 36: return 13; case 76: return 271; case 48: return 9; case 49: return 32; case 51: return 8; case 53: return 27; case 117: return 127;
        case 123: return 276; case 124: return 275; case 125: return 274; case 126: return 273; case 115: return 278; case 119: return 279; case 116: return 280; case 121: return 281;
        case 122: return 282; case 120: return 283; case 99: return 284; case 118: return 285; case 96: return 286; case 97: return 287; case 98: return 288; case 100: return 289;
        case 101: return 290; case 109: return 291; case 103: return 292; case 111: return 293; }
    NSString *s = e.charactersIgnoringModifiers.lowercaseString; unichar c = s.length ? [s characterAtIndex:0] : 0; return c < 127 ? c : 0;
}
static void key_event(int down, int sym, int scancode, int uni) {
    if (!sym) return; s_event e = {{0}}; e.b[0] = down ? 2 : 3; e.b[2] = down; e.b[4] = scancode; memcpy(e.b + 8, &sym, 4); memcpy(e.b + 12, &g_mod, 4); uint16_t u = uni; memcpy(e.b + 16, &u, 2); push(&e);
}
static void pump(void) {
    app_init(); NSEvent *ev;
    @autoreleasepool {
    while ((ev = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:nil inMode:NSDefaultRunLoopMode dequeue:YES])) {
        NSEventType t = ev.type; int handled = 0;
        if (t == NSEventTypeKeyDown || t == NSEventTypeKeyUp) {
            if (!(ev.modifierFlags & NSEventModifierFlagCommand)) { NSString *c = ev.characters; int uni = t == NSEventTypeKeyDown && c.length ? [c characterAtIndex:0] : 0;
                if (!(t == NSEventTypeKeyDown && ev.isARepeat)) key_event(t == NSEventTypeKeyDown, keysym(ev), ev.keyCode, uni < 0xf700 ? uni : 0); handled = 1; }
        } else if (t == NSEventTypeFlagsChanged) {
            static const struct { int code, sym, mod; NSUInteger flag; } m[] = {{56, 304, 1, NSEventModifierFlagShift}, {60, 303, 2, NSEventModifierFlagShift}, {59, 306, 0x40, NSEventModifierFlagControl},
                {62, 305, 0x80, NSEventModifierFlagControl}, {58, 308, 0x100, NSEventModifierFlagOption}, {61, 307, 0x200, NSEventModifierFlagOption}};
            for (int i = 0; i < 6; i++) if (m[i].code == ev.keyCode) { int down = (ev.modifierFlags & m[i].flag) != 0; if (down) g_mod |= m[i].mod; else g_mod &= ~m[i].mod; key_event(down, m[i].sym, ev.keyCode, 0); }
        } else if (g_win && (t == NSEventTypeMouseMoved || t == NSEventTypeLeftMouseDragged || t == NSEventTypeRightMouseDragged || t == NSEventTypeLeftMouseDown || t == NSEventTypeLeftMouseUp || t == NSEventTypeRightMouseDown || t == NSEventTypeRightMouseUp)) {
            NSPoint p = ev.locationInWindow; NSSize sz = g_win.contentView.bounds.size; int x = p.x * g_w / sz.width, y = g_h - 1 - p.y * g_h / sz.height;
            int inside = ev.window == g_win && x >= 0 && y >= 0 && x < g_w && y < g_h;
            if (inside) {
                s_event e = {{0}}; uint16_t ux = x, uy = y;
                if (t == NSEventTypeMouseMoved || t == NSEventTypeLeftMouseDragged || t == NSEventTypeRightMouseDragged) {
                    int16_t dx = ev.deltaX, dy = ev.deltaY; g_rx += dx; g_ry += dy; e.b[0] = 4; e.b[2] = g_btn; memcpy(e.b + 4, &ux, 2); memcpy(e.b + 6, &uy, 2); memcpy(e.b + 8, &dx, 2); memcpy(e.b + 10, &dy, 2); push(&e);
                } else {
                    int down = t == NSEventTypeLeftMouseDown || t == NSEventTypeRightMouseDown, b = (t == NSEventTypeLeftMouseDown || t == NSEventTypeLeftMouseUp) ? 1 : 3;
                    if (down) g_btn |= 1 << (b - 1); else g_btn &= ~(1 << (b - 1));
                    e.b[0] = down ? 5 : 6; e.b[2] = b; e.b[3] = down; memcpy(e.b + 4, &ux, 2); memcpy(e.b + 6, &uy, 2); push(&e);
                }
                g_mx = x; g_my = y;
            }
        }
        if (!handled) [NSApp sendEvent:ev];
    }
    }
    if (g_quit) { g_quit = 0; s_event e = {{0}}; e.b[0] = 12; push(&e); }
}
MAC(SDL_PumpEvents) { pump(); return 0; }
MAC(SDL_PollEvent) { pump(); if (g_qh == g_qt) return 0; if (a[0]) memcpy(P(a[0]), &g_q[g_qh], 20); if (a[0]) g_qh = (g_qh + 1) % 256; return 1; }
MAC(SDL_WaitEvent) { for (;;) { pump(); if (g_qh != g_qt) { if (a[0]) { memcpy(P(a[0]), &g_q[g_qh], 20); g_qh = (g_qh + 1) % 256; } return 1; } usleep(5000); } }
MAC(SDL_PushEvent) { s_event e; memcpy(&e, P(a[0]), 20); push(&e); return 0; }
MAC(SDL_EventState) { return 1; }
MAC(SDL_EnableUNICODE) { return 1; }
MAC(SDL_EnableKeyRepeat) { return 0; }
MAC(SDL_GetModState) { return g_mod; }
MAC(SDL_GetKeyName) { static uint32_t b; if (!b) b = A32(lo_alloc(16, 1)); snprintf(P(b), 16, "key %u", a[0]); return b; }
MAC(SDL_GetMouseState) { if (a[0]) *(int *)P(a[0]) = g_mx; if (a[1]) *(int *)P(a[1]) = g_my; return g_btn; }
MAC(SDL_GetRelativeMouseState) { if (a[0]) *(int *)P(a[0]) = g_rx; if (a[1]) *(int *)P(a[1]) = g_ry; g_rx = g_ry = 0; return g_btn; }

/* ---- joysticks: none ---- */
MAC(SDL_NumJoysticks) { return 0; }
MAC(SDL_JoystickOpen) { return 0; }
MAC(SDL_JoystickClose) { return 0; }
MAC(SDL_JoystickEventState) { return 0; }
MAC(SDL_JoystickGetAxis) { return 0; }
MAC(SDL_JoystickGetButton) { return 0; }
MAC(SDL_JoystickName) { return 0; }
MAC(SDL_JoystickNumAxes) { return 0; }
MAC(SDL_JoystickNumButtons) { return 0; }

/* ---- locks ---- */
MAC(SDL_CreateMutex) { pthread_mutex_t *m = lo_alloc(sizeof *m, 1); pthread_mutexattr_t at; pthread_mutexattr_init(&at); pthread_mutexattr_settype(&at, PTHREAD_MUTEX_RECURSIVE); pthread_mutex_init(m, &at); return A32(m); }
MAC(SDL_DestroyMutex) { return 0; }
MAC(SDL_mutexP) { return a[0] ? (uint32_t)pthread_mutex_lock(P(a[0])) : 0xffffffffu; }
MAC(SDL_mutexV) { return a[0] ? (uint32_t)pthread_mutex_unlock(P(a[0])) : 0xffffffffu; }
MAC(SDL_CreateCond) { pthread_cond_t *c = lo_alloc(sizeof *c, 1); pthread_cond_init(c, 0); return A32(c); }
MAC(SDL_DestroyCond) { return 0; }
MAC(SDL_CondSignal) { return (uint32_t)pthread_cond_signal(P(a[0])); }
MAC(SDL_CondWait) { return (uint32_t)pthread_cond_wait(P(a[0]), P(a[1])); }

/* ---- sound: SDL_mixer's channel mixer on an audio queue (signed 16-bit stereo). Sample-rate conversion by SDL is
   refused, so the program uses its own. ---- */
enum { NCH = 32 };
static struct { const int16_t *data; uint32_t frames, at; int vol, left, right; } g_ch[NCH];
static pthread_mutex_t g_alock = PTHREAD_MUTEX_INITIALIZER; static AudioQueueRef g_aq; static int g_freq = 22050, g_nch = 8;
static uint32_t g_music_cb, g_music_arg, g_post_cb, g_post_arg; static int16_t *g_lowbuf;   /* the program's own music and post-mix functions */
extern __thread uint8_t *pe2_teb;
static void audio_cb(void *u, AudioQueueRef q, AudioQueueBufferRef b) {
    int16_t *o = b->mAudioData; uint32_t frames = b->mAudioDataBytesCapacity / 4; memset(o, 0, frames * 4);
    pthread_mutex_lock(&g_alock);
    for (int c = 0; c < NCH; c++) { if (!g_ch[c].data) continue;
        for (uint32_t i = 0; i < frames && g_ch[c].at < g_ch[c].frames; i++, g_ch[c].at++) {
            int l = o[2 * i] + g_ch[c].data[2 * g_ch[c].at] * g_ch[c].vol * g_ch[c].left / (128 * 255), r = o[2 * i + 1] + g_ch[c].data[2 * g_ch[c].at + 1] * g_ch[c].vol * g_ch[c].right / (128 * 255);
            o[2 * i] = l > 32767 ? 32767 : l < -32768 ? -32768 : l; o[2 * i + 1] = r > 32767 ? 32767 : r < -32768 ? -32768 : r; }
        if (g_ch[c].at >= g_ch[c].frames) g_ch[c].data = 0; }
    pthread_mutex_unlock(&g_alock);
    /* Music the program makes itself (it fills a buffer when asked) and its pass over the finished mix. They are
       program code, run here on the audio thread with a program stack of its own. */
    if (g_music_cb || g_post_cb) {
        if (!pe2_teb) pe2_teb = m32_new_thread_block(1u << 20);
        if (!g_lowbuf) g_lowbuf = lo_alloc(16384, 1);
        if (frames * 4 <= 16384) {
            if (g_music_cb) { memset(g_lowbuf, 0, frames * 4); uint32_t args[3] = {g_music_arg, A32(g_lowbuf), frames * 4}; m32_call(g_music_cb, args, 3);
                for (uint32_t i = 0; i < frames * 2; i++) { int v = o[i] + g_lowbuf[i]; o[i] = v > 32767 ? 32767 : v < -32768 ? -32768 : v; } }
            if (g_post_cb) { memcpy(g_lowbuf, o, frames * 4); uint32_t args[3] = {g_post_arg, A32(g_lowbuf), frames * 4}; m32_call(g_post_cb, args, 3); memcpy(o, g_lowbuf, frames * 4); }
        }
    }
    b->mAudioDataByteSize = frames * 4; AudioQueueEnqueueBuffer(q, b, 0, 0);
}
MAC(Mix_OpenAudio) {
    if (g_aq) return 0; g_freq = a[0] ? a[0] : 22050;
    AudioStreamBasicDescription f = {0}; f.mSampleRate = g_freq; f.mFormatID = kAudioFormatLinearPCM; f.mFormatFlags = kLinearPCMFormatFlagIsSignedInteger | kLinearPCMFormatFlagIsPacked;
    f.mChannelsPerFrame = 2; f.mBitsPerChannel = 16; f.mBytesPerFrame = 4; f.mFramesPerPacket = 1; f.mBytesPerPacket = 4;
    if (AudioQueueNewOutput(&f, audio_cb, 0, 0, 0, 0, &g_aq)) { g_aq = 0; return 0xffffffffu; }
    for (int i = 0; i < 3; i++) { AudioQueueBufferRef b; AudioQueueAllocateBuffer(g_aq, 1024 * 4, &b); audio_cb(0, g_aq, b); }
    AudioQueueStart(g_aq, 0); return 0;
}
MAC(Mix_CloseAudio) { return 0; }
MAC(Mix_QuerySpec) { if (a[0]) *(int *)P(a[0]) = g_freq; if (a[1]) *(uint16_t *)P(a[1]) = 0x8010; if (a[2]) *(int *)P(a[2]) = 2; return g_aq ? 1 : 0; }   /* AUDIO_S16LSB */
MAC(Mix_AllocateChannels) { if ((int)a[0] > 0) g_nch = a[0] > NCH ? NCH : a[0]; return g_nch; }
MAC(Mix_PlayChannelTimed) {
    int c = (int)a[0]; s_chunk *k = P(a[1]); if (!k) return 0xffffffffu;
    pthread_mutex_lock(&g_alock);
    if (c < 0) { for (c = 0; c < g_nch && g_ch[c].data; c++); }
    if (c >= NCH) { pthread_mutex_unlock(&g_alock); return 0xffffffffu; }
    g_ch[c].data = P(k->abuf); g_ch[c].frames = k->alen / 4; g_ch[c].at = 0; g_ch[c].vol = k->volume; if (!g_ch[c].left && !g_ch[c].right) g_ch[c].left = g_ch[c].right = 255;
    pthread_mutex_unlock(&g_alock); return c;
}
MAC(Mix_Playing) { int c = (int)a[0], n = 0; if (c >= 0 && c < NCH) return g_ch[c].data != 0; for (c = 0; c < NCH; c++) n += g_ch[c].data != 0; return n; }
MAC(Mix_HaltChannel) { pthread_mutex_lock(&g_alock); for (int c = 0; c < NCH; c++) if ((int)a[0] < 0 || c == (int)a[0]) g_ch[c].data = 0; pthread_mutex_unlock(&g_alock); return 0; }
MAC(Mix_SetPanning) { int c = (int)a[0]; if (c >= 0 && c < NCH) { g_ch[c].left = a[1] & 255; g_ch[c].right = a[2] & 255; } return 1; }
MAC(Mix_UnregisterAllEffects) { int c = (int)a[0]; if (c >= 0 && c < NCH) g_ch[c].left = g_ch[c].right = 255; return 1; }
MAC(Mix_Volume) { return 128; }
MAC(Mix_SetPostMix) { g_post_arg = a[1]; g_post_cb = getenv("M32_NO_MUSIC") ? 0 : a[0]; return 0; }
MAC(Mix_HookMusic) { g_music_arg = a[1]; g_music_cb = getenv("M32_NO_MUSIC") ? 0 : a[0]; return 0; }
/* Music from a file: MIDI plays through the system's General MIDI synthesizer (a MusicPlayer), anything else
   (Ogg, MP3, WAV, AIFF) through AVAudioPlayer. The program's Mix_Music * is a token in low memory holding the slot. */
#define NMUS 64
static struct { MusicSequence seq; AVAudioPlayer *ap; MusicTimeStamp len; } g_mus[NMUS];
static MusicPlayer g_mp; static int g_mplaying = -1, g_mvol = 128, g_mpaused;
static pthread_mutex_t g_mus_lock = PTHREAD_MUTEX_INITIALIZER;
static int mus_slot(uint32_t tok) { if (!tok) return -1; uint32_t i = *(uint32_t *)P(tok); return i < NMUS && (g_mus[i].seq || g_mus[i].ap) ? (int)i : -1; }
static void mus_apply_volume(void) {
    if (g_mplaying < 0) return;
    if (g_mus[g_mplaying].ap) { g_mus[g_mplaying].ap.volume = g_mvol / 128.0f; return; }
    AUGraph gr; UInt32 nn = 0;
    if (MusicSequenceGetAUGraph(g_mus[g_mplaying].seq, &gr) || AUGraphGetNodeCount(gr, &nn)) return;
    for (UInt32 k = 0; k < nn; k++) {
        AUNode nd; AudioComponentDescription d; AudioUnit u;
        if (!AUGraphGetIndNode(gr, k, &nd) && !AUGraphNodeInfo(gr, nd, &d, &u) && d.componentType == kAudioUnitType_Output)
            AudioUnitSetParameter(u, kHALOutputParam_Volume, kAudioUnitScope_Global, 0, g_mvol / 128.0f, 0);
    }
}
static void mus_stop(void) {
    if (g_mplaying < 0) return;
    if (g_mus[g_mplaying].ap) [g_mus[g_mplaying].ap stop]; else if (g_mp) MusicPlayerStop(g_mp);
    g_mplaying = -1; g_mpaused = 0;
}
MAC(Mix_LoadMUS) {
    if (getenv("M32_NO_MUSIC")) return 0;
    NSString *path = [NSString stringWithUTF8String:S(0)]; if (!path) return 0;
    NSData *head = [[NSFileHandle fileHandleForReadingAtPath:path] readDataOfLength:4]; if (head.length < 4) return 0;
    pthread_mutex_lock(&g_mus_lock);
    int i = 0; while (i < NMUS && (g_mus[i].seq || g_mus[i].ap)) i++;
    uint32_t tok = 0;
    if (i < NMUS) {
        NSURL *url = [NSURL fileURLWithPath:path];
        if (!memcmp(head.bytes, "MThd", 4)) {
            MusicSequence s = 0;
            if (!NewMusicSequence(&s) && !MusicSequenceFileLoad(s, (__bridge CFURLRef)url, kMusicSequenceFile_MIDIType, 0)) {
                UInt32 nt = 0; MusicSequenceGetTrackCount(s, &nt); MusicTimeStamp len = 0;
                for (UInt32 t = 0; t < nt; t++) {
                    MusicTrack tr; MusicTimeStamp l = 0; UInt32 sz = sizeof l;
                    if (!MusicSequenceGetIndTrack(s, t, &tr) && !MusicTrackGetProperty(tr, kSequenceTrackProperty_TrackLength, &l, &sz) && l > len) len = l;
                }
                g_mus[i].seq = s; g_mus[i].len = len;
            } else if (s) DisposeMusicSequence(s);
        } else {
            AVAudioPlayer *ap = [[AVAudioPlayer alloc] initWithContentsOfURL:url error:nil];
            if (ap && [ap prepareToPlay]) g_mus[i].ap = ap; else [ap release];
        }
        if (g_mus[i].seq || g_mus[i].ap) { tok = A32(lo_alloc(4, 1)); *(uint32_t *)P(tok) = (uint32_t)i; }
    }
    pthread_mutex_unlock(&g_mus_lock);
    if (!tok) fprintf(stderr, "m32: music %s could not be read\n", S(0));
    return tok;
}
static uint32_t mus_play(uint32_t tok, int loops) {
    pthread_mutex_lock(&g_mus_lock);
    int i = mus_slot(tok); uint32_t r = 0xffffffffu;
    if (i >= 0) {
        mus_stop();
        if (g_mus[i].ap) {
            g_mus[i].ap.numberOfLoops = loops < 0 ? -1 : (loops > 1 ? loops - 1 : 0); g_mus[i].ap.currentTime = 0;
            if ([g_mus[i].ap play]) r = 0;
        } else {
            UInt32 nt = 0; MusicSequenceGetTrackCount(g_mus[i].seq, &nt);
            for (UInt32 t = 0; t < nt; t++) {   /* each track repeats over the whole piece's length; 0 loops = forever */
                MusicTrack tr; MusicTrackLoopInfo li = {g_mus[i].len, loops < 0 ? 0 : (loops > 1 ? loops : 1)};
                if (!MusicSequenceGetIndTrack(g_mus[i].seq, t, &tr)) MusicTrackSetProperty(tr, kSequenceTrackProperty_LoopInfo, &li, sizeof li);
            }
            if (!g_mp) NewMusicPlayer(&g_mp);
            if (g_mp && !MusicPlayerSetSequence(g_mp, g_mus[i].seq) && !MusicPlayerSetTime(g_mp, 0) && !MusicPlayerPreroll(g_mp) && !MusicPlayerStart(g_mp)) r = 0;
        }
        if (!r) { g_mplaying = i; mus_apply_volume(); }
        if (r || getenv("M32_TRACE")) fprintf(stderr, "m32: music %s %s\n", g_mus[i].ap ? "audio file" : "MIDI", r ? "did not start" : "playing");
    }
    pthread_mutex_unlock(&g_mus_lock); return r;
}
MAC(Mix_PlayMusic) { return mus_play(a[0], (int)a[1]); }
MAC(Mix_FadeInMusic) { return mus_play(a[0], (int)a[1]); }
MAC(Mix_HaltMusic) { pthread_mutex_lock(&g_mus_lock); mus_stop(); pthread_mutex_unlock(&g_mus_lock); return 0; }
MAC(Mix_FadeOutMusic) { pthread_mutex_lock(&g_mus_lock); mus_stop(); pthread_mutex_unlock(&g_mus_lock); return 1; }
MAC(Mix_FreeMusic) {
    pthread_mutex_lock(&g_mus_lock);
    int i = mus_slot(a[0]);
    if (i >= 0) {
        if (i == g_mplaying) mus_stop();
        if (g_mus[i].ap) [g_mus[i].ap release]; else DisposeMusicSequence(g_mus[i].seq);
        g_mus[i].ap = nil; g_mus[i].seq = 0; *(uint32_t *)P(a[0]) = NMUS;
    }
    pthread_mutex_unlock(&g_mus_lock); return 0;
}
MAC(Mix_PlayingMusic) {
    pthread_mutex_lock(&g_mus_lock); int r = 0, i = g_mplaying;
    if (i >= 0 && g_mpaused) r = 1;
    else if (i >= 0 && g_mus[i].ap) r = g_mus[i].ap.playing;
    else if (i >= 0) { Boolean on = 0; MusicPlayerIsPlaying(g_mp, &on); r = on; }
    pthread_mutex_unlock(&g_mus_lock); return (uint32_t)r;
}
MAC(Mix_PausedMusic) { return (uint32_t)g_mpaused; }
MAC(Mix_PauseMusic) {
    pthread_mutex_lock(&g_mus_lock); int i = g_mplaying;
    if (i >= 0 && !g_mpaused) { if (g_mus[i].ap) [g_mus[i].ap pause]; else MusicPlayerStop(g_mp); g_mpaused = 1; }
    pthread_mutex_unlock(&g_mus_lock); return 0;
}
MAC(Mix_ResumeMusic) {
    pthread_mutex_lock(&g_mus_lock); int i = g_mplaying;
    if (i >= 0 && g_mpaused) { if (g_mus[i].ap) [g_mus[i].ap play]; else MusicPlayerStart(g_mp); g_mpaused = 0; }
    pthread_mutex_unlock(&g_mus_lock); return 0;
}
MAC(Mix_VolumeMusic) {
    pthread_mutex_lock(&g_mus_lock); int old = g_mvol, v = (int)a[0];
    if (v >= 0) { g_mvol = v > 128 ? 128 : v; mus_apply_volume(); }
    pthread_mutex_unlock(&g_mus_lock); return (uint32_t)old;
}
MAC(Mix_Linked_Version) { static uint32_t v; if (!v) { v = A32(lo_alloc(4, 1)); memcpy(P(v), "\x01\x02\x0c", 3); } return v; }   /* 1.2.12, the last 1.2: older ones carry bugs programs work around */
MAC(SDL_BuildAudioCVT) { return 0; }                          /* "no conversion": the program then resamples itself */
MAC(SDL_ConvertAudio) { return 0; }
MAC(SDL_PauseAudio) { return 0; }
MAC(SDL_LockAudio) { pthread_mutex_lock(&g_alock); return 0; }
MAC(SDL_UnlockAudio) { pthread_mutex_unlock(&g_alock); return 0; }

/* ---- network play: not available yet ---- */
MAC(SDLNet_Init) { return 0; }
MAC(SDLNet_ResolveHost) { return 0xffffffffu; }
MAC(SDLNet_UDP_Open) { return 0; }
MAC(SDLNet_UDP_Recv) { return 0; }
MAC(SDLNet_UDP_Send) { return 0; }
MAC(SDLNet_AllocPacket) { return 0; }

/* ---- system services the program's own start-up code used; a rewritten program starts at its main, so these only
   have to exist ---- */
MAC(CFBundleGetMainBundle) { return 0; }
MAC(CFBundleCopyBundleURL) { return 0; }
MAC(CFBundleGetInfoDictionary) { return 0; }
MAC(CFRelease) { return 0; }
MAC(CFStringCreateWithCString) { return 0; }
MAC(CFURLCreateCopyDeletingLastPathComponent) { return 0; }
MAC(CFURLGetFileSystemRepresentation) { return 0; }
MAC(CFUserNotificationDisplayNotice) { if (a[3]) fprintf(stderr, "m32: the program shows a notice\n"); return 0; }
MAC(CPSEnableForegroundOperation) { return 0; }
MAC(CPSGetCurrentProcess) { return 0; }
MAC(CPSSetFrontProcess) { return 0; }
MAC(NSAllocateMemoryPages) { return pages_alloc((a[0] + 0xfff) & ~0xfffu); }
MAC(NSDeallocateMemoryPages) { pages_free(a[0], (a[1] + 0xfff) & ~0xfffu); return 0; }
MAC(objc_msgSend) { return 0; }

/* ---- CD audio, hats, effects, PNG screenshots, sample-rate library: answered "not available" ---- */
MAC(SDL_CDName) { return 0; }
MAC(SDL_CDNumDrives) { return 0; }
MAC(SDL_CDOpen) { return 0; }
MAC(SDL_CDPlayTracks) { return 0xffffffffu; }
MAC(SDL_CDResume) { return 0xffffffffu; }
MAC(SDL_CDStatus) { return 0xffffffffu; }
MAC(SDL_CDStop) { return 0xffffffffu; }
MAC(SDL_CDClose) { return 0; }
MAC(SDL_JoystickGetHat) { return 0; }
MAC(SDL_JoystickNumHats) { return 0; }
MAC(Mix_RegisterEffect) { return 1; }
MAC(Mix_SetMusicCMD) { return 0; }
MAC(Mix_SetMusicPosition) { return 0xffffffffu; }
MAC(png_create_write_struct) { return 0; }
MAC(png_create_info_struct) { return 0; }
MAC(png_destroy_write_struct) { return 0; }
MAC(png_init_io) { return 0; }
MAC(png_set_IHDR) { return 0; }
MAC(png_set_PLTE) { return 0; }
MAC(png_write_info) { return 0; }
MAC(png_write_row) { return 0; }
MAC(png_write_end) { return 0; }
MAC(src_simple) { return 1; }
