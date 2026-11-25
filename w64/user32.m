/* Windows, messages, keyboard, mouse and raw input of 64-bit programs, on Cocoa. The program's main thread is the Mac main thread. */
#include "w64.h"
#import <Cocoa/Cocoa.h>
#import <QuartzCore/QuartzCore.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
typedef WINAPI64 int64_t (*wndproc)(void *, uint32_t, uint64_t, int64_t);
typedef struct { void *h; uint32_t m, pad; uint64_t w; int64_t l; uint32_t t; int32_t x, y; } msg64;
typedef struct w64win { NSWindow *win; wndproc proc; int64_t data[8]; uint32_t style, ex; char title[256], cls[64]; int shown; uint32_t tid; int msgonly; } w64win;
static struct { char n[64]; wndproc p; } g_cls[512]; static int g_ncls; static w64win *g_w[512]; static int g_nw; static msg64 g_q[4096]; static uint32_t g_qr, g_qw; static pthread_mutex_t g_m = PTHREAD_MUTEX_INITIALIZER; static int g_quit = -1; static uint8_t g_key[256]; static double g_mx, g_my; static int g_hide, g_raw; static w64win *g_focus;
static struct { int32_t dx, dy; uint32_t btn, wheel, vk, scan, up, kind; } g_rawq[256]; static uint32_t g_rawn;
#define U(n, r, ...) W64(user32, n, r, __VA_ARGS__)
#define BOTH(n, r, args, body) W64(user32, n##A, r, args) body W64(user32, n##W, r, args) body
static uint32_t g_qt[4096]; static pthread_cond_t g_qc = PTHREAD_COND_INITIALIZER; static uint32_t g_quit_t;
static uint32_t self(void) { uint8_t *t = w64_teb(); return t ? *(uint32_t *)(t + 0x48) : 0; }
/* Cocoa lives on the Mac main thread; the program runs on its own threads */
static void on_main(void (^b)(void)) { if (pthread_main_np()) b(); else dispatch_sync(dispatch_get_main_queue(), b); }
static void postt(uint32_t tid, w64win *w, uint32_t m, uint64_t wp, int64_t lp) { pthread_mutex_lock(&g_m); if (g_qw - g_qr < 4096) { g_qt[g_qw % 4096] = tid; msg64 *x = &g_q[g_qw++ % 4096]; x->h = w; x->m = m; x->w = wp; x->l = lp; x->t = (uint32_t)(clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1000000); x->x = (int)g_mx; x->y = (int)g_my; } else fprintf(stderr, "user32: message queue full\n"); pthread_cond_broadcast(&g_qc); pthread_mutex_unlock(&g_m); void w64_wake(void); w64_wake(); }
static void post(w64win *w, uint32_t m, uint64_t wp, int64_t lp) { if (w && (m == 0xf || m == 0x200)) { pthread_mutex_lock(&g_m); for (uint32_t i = g_qr; i != g_qw; i++) { msg64 *x = &g_q[i % 4096]; if (x->h == w && x->m == m && (m == 0xf || i + 1 == g_qw)) { x->w = wp; x->l = lp; x->x = (int)g_mx; x->y = (int)g_my; pthread_mutex_unlock(&g_m); return; } } pthread_mutex_unlock(&g_m); } postt(w ? w->tid : self(), w, m, wp, lp); }
/* a message sent to another thread's window runs on that thread, when it next looks at its messages */
typedef struct sreq { struct sreq *next; w64win *w; uint32_t m; uint64_t wp; int64_t lp, res; int done; } sreq; static sreq *g_sr;
static void drain(void) { uint32_t me = self(); for (;;) { pthread_mutex_lock(&g_m); sreq **p = &g_sr; while (*p && (*p)->w->tid != me) p = &(*p)->next; sreq *q = *p; if (q) *p = q->next; pthread_mutex_unlock(&g_m); if (!q) return; q->res = q->w->proc ? q->w->proc(q->w, q->m, q->wp, q->lp) : 0; pthread_mutex_lock(&g_m); q->done = 1; pthread_cond_broadcast(&g_qc); pthread_mutex_unlock(&g_m); } }
static void qwait(int ms) { struct timespec ts = {0, ms * 1000000}; pthread_cond_timedwait_relative_np(&g_qc, &g_m, &ts); }
static int64_t wsend(w64win *w, uint32_t m, uint64_t wp, int64_t lp) { if (!w || !w->proc) return 0; uint32_t me = self(); if (!w->tid || w->tid == me) return w->proc(w, m, wp, lp); if (!me) { postt(w->tid, w, m, wp, lp); return 0; }
    sreq q = {0, w, m, wp, lp}; pthread_mutex_lock(&g_m); sreq **p = &g_sr; while (*p) p = &(*p)->next; *p = &q; pthread_cond_broadcast(&g_qc); while (!q.done) { pthread_mutex_unlock(&g_m); drain(); pthread_mutex_lock(&g_m); if (!q.done) qwait(10); } pthread_mutex_unlock(&g_m); return q.res; }
@interface W64View : NSView @end
@implementation W64View
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent *)e { return YES; }
- (void)keyDown:(NSEvent *)e {}
@end
@interface W64Win : NSWindow @end
@implementation W64Win
- (BOOL)canBecomeKeyWindow { return YES; }
- (BOOL)canBecomeMainWindow { return YES; }
@end
@interface W64Del : NSObject <NSWindowDelegate> { @public w64win *w; } @end
@implementation W64Del
- (BOOL)windowShouldClose:(id)s { post(w, 0x10, 0, 0); return NO; }
- (void)windowDidBecomeKey:(id)n { g_focus = w; post(w, 0x1c, 1, 0); post(w, 6, 1, 0); post(w, 7, 0, 0); }
- (void)windowDidResignKey:(id)n { memset(g_key, 0, 256); post(w, 6, 0, 0); post(w, 8, 0, 0); post(w, 0x1c, 0, 0); }
- (void)windowDidResize:(id)n { NSSize s = w->win.contentView.bounds.size; post(w, 5, 0, (int64_t)s.height << 16 | (int)s.width); }
@end
/* Mac key code -> {virtual key, scan code}; scan bit 0x100 = extended */
static const uint16_t km[128][2] = {[0]={'A',0x1e},[1]={'S',0x1f},[2]={'D',0x20},[3]={'F',0x21},[4]={'H',0x23},[5]={'G',0x22},[6]={'Z',0x2c},[7]={'X',0x2d},[8]={'C',0x2e},[9]={'V',0x2f},[11]={'B',0x30},[12]={'Q',0x10},[13]={'W',0x11},[14]={'E',0x12},[15]={'R',0x13},[16]={'Y',0x15},[17]={'T',0x14},[18]={'1',2},[19]={'2',3},[20]={'3',4},[21]={'4',5},[22]={'6',7},[23]={'5',6},[24]={0xbb,0xd},[25]={'9',0xa},[26]={'7',8},[27]={0xbd,0xc},[28]={'8',9},[29]={'0',0xb},[30]={0xdd,0x1b},[31]={'O',0x18},[32]={'U',0x16},[33]={0xdb,0x1a},[34]={'I',0x17},[35]={'P',0x19},[36]={0xd,0x1c},[37]={'L',0x26},[38]={'J',0x24},[39]={0xde,0x28},[40]={'K',0x25},[41]={0xba,0x27},[42]={0xdc,0x2b},[43]={0xbc,0x33},[44]={0xbf,0x35},[45]={'N',0x31},[46]={'M',0x32},[47]={0xbe,0x34},[48]={9,0xf},[49]={0x20,0x39},[50]={0xc0,0x29},[51]={8,0xe},[53]={0x1b,1},[54]={0x5c,0x15c},[55]={0x5b,0x15b},[56]={0xa0,0x2a},[57]={0x14,0x3a},[58]={0xa4,0x38},[59]={0xa2,0x1d},[60]={0xa1,0x36},[61]={0xa5,0x138},[62]={0xa3,0x11d},[65]={0x6e,0x53},[67]={0x6a,0x37},[69]={0x6b,0x4e},[75]={0x6f,0x135},[76]={0xd,0x11c},[78]={0x6d,0x4a},[82]={0x60,0x52},[83]={0x61,0x4f},[84]={0x62,0x50},[85]={0x63,0x51},[86]={0x64,0x4b},[87]={0x65,0x4c},[88]={0x66,0x4d},[89]={0x67,0x47},[91]={0x68,0x48},[92]={0x69,0x49},[96]={0x74,0x3f},[97]={0x75,0x40},[98]={0x76,0x41},[99]={0x72,0x3d},[100]={0x77,0x42},[101]={0x78,0x43},[103]={0x7a,0x57},[109]={0x79,0x44},[111]={0x7b,0x58},[114]={0x2d,0x152},[115]={0x24,0x147},[116]={0x21,0x149},[117]={0x2e,0x153},[118]={0x73,0x3e},[119]={0x23,0x14f},[120]={0x71,0x3c},[121]={0x22,0x151},[122]={0x70,0x3b},[123]={0x25,0x14b},[124]={0x27,0x14d},[125]={0x28,0x150},[126]={0x26,0x148}};
static void rawpush(int kind, int dx, int dy, uint32_t btn, uint32_t wheel, uint32_t vk, uint32_t sc, int up) { if (!(g_raw & (kind ? 2 : 1))) return; uint32_t i = g_rawn++ % 256; g_rawq[i].kind = kind; g_rawq[i].dx = dx; g_rawq[i].dy = dy; g_rawq[i].btn = btn; g_rawq[i].wheel = wheel; g_rawq[i].vk = vk; g_rawq[i].scan = sc; g_rawq[i].up = up; post(g_focus, 0xff, 0, 0x1000 + i); }
static void keyev(w64win *w, int code, int down, int rep) { uint32_t vk = km[code & 127][0], sc = km[code & 127][1]; if (!vk) return; uint32_t g = vk >= 0xa0 && vk <= 0xa1 ? 0x10 : vk >= 0xa2 && vk <= 0xa3 ? 0x11 : vk >= 0xa4 && vk <= 0xa5 ? 0x12 : vk; g_key[vk] = g_key[g] = down ? 0x80 : 0; int sys = g == 0x12 || (g_key[0x12] && g != 0x11); rawpush(1, 0, 0, 0, 0, g, sc, !down); post(w, (sys ? 0x104 : 0x100) + !down, g, 1 | (int64_t)(sc & 0xff) << 16 | (int64_t)(sc >> 8) << 24 | (rep ? 1ll << 30 : 0) | (down ? 0 : 3ll << 30)); }
static void mouse(w64win *w, uint32_t m, int vk, int down, uint32_t rbtn, uint64_t extra) { if (vk) g_key[vk] = down ? 0x80 : 0; uint64_t k = (g_key[1] ? 1 : 0) | (g_key[2] ? 2 : 0) | (g_key[0x10] ? 4 : 0) | (g_key[0x11] ? 8 : 0) | (g_key[4] ? 16 : 0); post(w, m, k | extra, ((int64_t)(int)g_my & 0xffff) << 16 | ((int)g_mx & 0xffff)); if (rbtn) rawpush(0, 0, 0, rbtn, (uint32_t)(extra >> 16), 0, 0, 0); }
static void poschanged(w64win *w) { NSRect c = [w->win contentRectForFrameRect:w->win.frame]; int32_t wp[10] = {0}; uint8_t b[40] = {0}; int32_t v[5] = {(int)c.origin.x, (int)([NSScreen mainScreen].frame.size.height - c.origin.y - c.size.height), (int)c.size.width, (int)c.size.height, 0}; memcpy(b + 16, v, 20); (void)wp; wsend(w, 0x47, 0, (int64_t)b); }
static w64win *of(NSWindow *n) { for (int i = 0; i < g_nw; i++) if (g_w[i] && g_w[i]->win == n) return g_w[i]; return 0; }
static int g_app;
static void events(int wait) {
    @autoreleasepool { NSEvent *e; NSDate *until = wait ? [NSDate dateWithTimeIntervalSinceNow:0.5] : nil;
    while ((e = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:until inMode:NSDefaultRunLoopMode dequeue:YES])) { until = nil; w64win *w = of(e.window); if (!w) w = g_focus; int fwd = 1;
        if (w) { NSPoint p = e.window == w->win ? e.locationInWindow : [w->win convertPointFromScreen:[NSEvent mouseLocation]]; double H = w->win.contentView.bounds.size.height;
            switch (e.type) {
            case NSEventTypeKeyDown: if (!(e.modifierFlags & NSEventModifierFlagCommand)) { keyev(w, e.keyCode, 1, e.isARepeat); fwd = 0; } break;
            case NSEventTypeKeyUp: keyev(w, e.keyCode, 0, 0); fwd = 0; break;
            case NSEventTypeFlagsChanged: { uint32_t vk = km[e.keyCode & 127][0]; if (vk) keyev(w, e.keyCode, !g_key[vk], 0); break; }
            case NSEventTypeMouseMoved: case NSEventTypeLeftMouseDragged: case NSEventTypeRightMouseDragged: case NSEventTypeOtherMouseDragged: g_mx = p.x; g_my = H - p.y; { static double fx, fy; fx += e.deltaX; fy += e.deltaY; int ix = (int)fx, iy = (int)fy; fx -= ix; fy -= iy; if (ix || iy) rawpush(0, ix, iy, 0, 0, 0, 0, 0); } mouse(w, 0x200, 0, 0, 0, 0); break;
            case NSEventTypeLeftMouseDown: g_mx = p.x; g_my = H - p.y; mouse(w, 0x201, 1, 1, 1, 0); break; case NSEventTypeLeftMouseUp: mouse(w, 0x202, 1, 0, 2, 0); break;
            case NSEventTypeRightMouseDown: mouse(w, 0x204, 2, 1, 4, 0); break; case NSEventTypeRightMouseUp: mouse(w, 0x205, 2, 0, 8, 0); break; case NSEventTypeOtherMouseDown: mouse(w, 0x207, 4, 1, 0x10, 0); break; case NSEventTypeOtherMouseUp: mouse(w, 0x208, 4, 0, 0x20, 0); break;
            case NSEventTypeScrollWheel: { int d = (int)(e.hasPreciseScrollingDeltas ? e.scrollingDeltaY * 12 : e.scrollingDeltaY * 120); if (d) mouse(w, 0x20a, 0, 0, 0x400, (uint64_t)(uint16_t)d << 16); break; }
            default: break; } }
        if (fwd) [NSApp sendEvent:e]; } } }
void w64_main_loop(void) { for (;;) @autoreleasepool { if (g_app) events(1); else CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.2, true); } }
static void pump(int wait) { drain(); if (wait) { pthread_mutex_lock(&g_m); qwait(10); pthread_mutex_unlock(&g_m); drain(); } }
typedef struct { w64win *w; uint64_t id; uint32_t ms, tid; uint64_t due; void *f; } tmr; static tmr g_tm[256]; static uint64_t g_tid = 1000;
static uint64_t nowms(void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1000000; }
static int due(msg64 *o, w64win *w) { uint32_t me = self(); uint64_t t = nowms(); for (int i = 0; i < 256; i++) if (g_tm[i].ms && g_tm[i].tid == me && (!w || g_tm[i].w == w) && t >= g_tm[i].due) { g_tm[i].due = t + g_tm[i].ms; memset(o, 0, sizeof *o); o->h = g_tm[i].w; o->m = 0x113; o->w = g_tm[i].id; o->l = (int64_t)g_tm[i].f; o->t = (uint32_t)t; return 1; } return 0; }
static int reg(const char *n, wndproc p) { for (int i = 0; i < g_ncls; i++) if (!strcasecmp(g_cls[i].n, n)) { g_cls[i].p = p; return 0xc000 + i; } if (g_ncls == 512) return 0; snprintf(g_cls[g_ncls].n, 64, "%s", n); g_cls[g_ncls].p = p; return 0xc000 + g_ncls++; }
static const char *nrw(const uint16_t *w, char *b, int n) { int i = 0; for (; w && w[i] && i < n - 1; i++) b[i] = (char)w[i]; b[i] = 0; return b; }
U(RegisterClassExA, uint16_t, const uint64_t *c) { return reg((char *)c[8], (wndproc)c[1]); }
U(RegisterClassExW, uint16_t, const uint64_t *c) { char b[64]; return reg(nrw((uint16_t *)c[8], b, 64), (wndproc)c[1]); }
U(RegisterClassA, uint16_t, const uint64_t *c) { return reg((char *)c[8], (wndproc)c[1]); }
U(RegisterClassW, uint16_t, const uint64_t *c) { char b[64]; return reg(nrw((uint16_t *)c[8], b, 64), (wndproc)c[1]); }
U(UnregisterClassA, int, void *a, void *b) { return 1; }
U(UnregisterClassW, int, void *a, void *b) { return 1; }
/* Windows activates a window when its program shows it; macOS may delay or refuse focus, and then no key event arrives */
static void showwin(w64win *o) { if (getenv("W64_TRACE")) fprintf(stderr, "win: show %p %s\n", o, o->cls); if (o->msgonly) return; on_main(^{ if (o->ex & 0x08000000 || o->style & 0x80000000 && !(o->style & 0xc00000) && o->ex & 0x80) [o->win orderFront:nil]; else { [NSApp activateIgnoringOtherApps:YES]; [o->win makeKeyAndOrderFront:nil]; } }); o->shown = 1; post(o, 0xf, 0, 0); g_focus = o; wsend(o, 0x18, 1, 0); poschanged(o); if (!o->win.isKeyWindow) { post(o, 0x1c, 1, 0); post(o, 6, 1, 0); post(o, 7, 0, 0); } }
static w64win *mkwin(const char *cls, uint64_t atom, const char *title, uint32_t ex, uint32_t style, int x0, int y0, int w0, int h0, void *inst, void *param, int msgonly) { __block int ww = w0, hh = h0; int w = w0, h = h0;
    w64win *o = calloc(1, sizeof *o); for (int i = 0; i < g_ncls; i++) if (atom ? atom == 0xc000u + i : !strcasecmp(g_cls[i].n, cls)) o->proc = g_cls[i].p; if (!o->proc) { free(o); return 0; }
    if (getenv("W64_TRACE")) fprintf(stderr, "win: create %p %s \"%s\" style %x ex %x %d,%d %dx%d thread %u only %d\n", o, cls ? cls : "#", title ? title : "", style, ex, x0, y0, w0, h0, self(), msgonly); o->tid = self(); if (msgonly) o->msgonly = 1; else on_main(^{ @autoreleasepool { [NSApplication sharedApplication]; static int once; int x = x0, y = y0, w = w0, h = h0; if (!once++) { [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular]; [NSApp finishLaunching]; }
    if (w == (int)0x80000000 || w <= 0) w = 1280; if (h == (int)0x80000000 || h <= 0) h = 720; int cap = (style & 0xc00000) == 0xc00000; NSRect f = NSMakeRect(0, 0, w, h); NSRect sf = [NSScreen mainScreen].frame; if (x == (int)0x80000000) { x = 60; y = 60; }
    o->win = [[W64Win alloc] initWithContentRect:NSMakeRect(x, sf.size.height - y - h, w, h) styleMask:cap ? NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable : NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO]; W64View *v = [[W64View alloc] initWithFrame:f]; v.wantsLayer = YES; o->win.contentView = v; o->win.releasedWhenClosed = NO; o->win.acceptsMouseMovedEvents = YES; o->win.title = [NSString stringWithUTF8String:title ? title : ""]; W64Del *d = [W64Del new]; d->w = o; o->win.delegate = d; g_app = 1; ww = w; hh = h; } }); if (!msgonly) { w = ww; h = hh; }
    o->style = style; o->ex = ex; snprintf(o->cls, 64, "%s", cls ? cls : ""); { int k = 0; while (k < g_nw && g_w[k]) k++; if (k < 512) { g_w[k] = o; if (k == g_nw) g_nw++; } }
    uint64_t cs[10] = {(uint64_t)param, (uint64_t)inst, 0, 0, (uint64_t)(uint32_t)w << 32 | (uint32_t)h, 0, style, 0, 0, ex}; if (!wsend(o, 0x81, 0, (int64_t)cs) || wsend(o, 1, 0, (int64_t)cs) == -1) return 0; if (msgonly) return o; post(o, 5, 0, (int64_t)h << 16 | w); if (style & 0x10000000) showwin(o); return o; }
U(CreateWindowExA, w64win *, uint32_t ex, const char *c, const char *t, uint32_t st, int x, int y, int w, int h, void *p, void *m, void *i, void *pr) { return mkwin((uint64_t)c < 0x10000 ? 0 : c, (uint64_t)c < 0x10000 ? (uint64_t)c : 0, t, ex, st, x, y, w, h, i, pr, p == (void *)-3); }
U(CreateWindowExW, w64win *, uint32_t ex, const uint16_t *c, const uint16_t *t, uint32_t st, int x, int y, int w, int h, void *p, void *m, void *i, void *pr) { char a[64], b[256]; int at = (uint64_t)c < 0x10000; return mkwin(at ? 0 : nrw(c, a, 64), at ? (uint64_t)c : 0, nrw(t, b, 256), ex, st, x, y, w, h, i, pr, p == (void *)-3); }
NSView *w64_view(void *h) { return ((w64win *)h)->win.contentView; }
U(ShowWindow, int, w64win *w, int c) { int was = w->shown; if (!w) return 0; if (c) showwin(w); else { on_main(^{ [w->win orderOut:nil]; }); w->shown = 0; } return was; }
U(DestroyWindow, int, w64win *w) { if (!w) return 0; wsend(w, 2, 0, 0); on_main(^{ [w->win orderOut:nil]; }); for (int i = 0; i < g_nw; i++) if (g_w[i] == w) g_w[i] = 0; if (g_focus == w) g_focus = 0; return 1; }
U(UpdateWindow, int, void *w) { return 1; }
U(IsWindow, int, w64win *w) { for (int i = 0; i < g_nw; i++) if (w && g_w[i] == w) return 1; return 0; }
U(IsWindowVisible, int, w64win *w) { return w && w->shown; }
U(IsIconic, int, w64win *w) { return w && w->win.miniaturized; }
U(GetClientRect, int, w64win *w, int32_t *r) { NSSize s = w->win.contentView.bounds.size; r[0] = r[1] = 0; r[2] = s.width; r[3] = s.height; return 1; }
static void org(w64win *w, int *x, int *y) { NSRect c = [w->win contentRectForFrameRect:w->win.frame]; *x = c.origin.x; *y = [NSScreen mainScreen].frame.size.height - c.origin.y - c.size.height; }
U(GetWindowRect, int, w64win *w, int32_t *r) { int x, y; org(w, &x, &y); NSSize s = w->win.contentView.bounds.size; r[0] = x; r[1] = y; r[2] = x + s.width; r[3] = y + s.height; return 1; }
U(ClientToScreen, int, w64win *w, int32_t *p) { int x, y; org(w, &x, &y); p[0] += x; p[1] += y; return 1; }
U(ScreenToClient, int, w64win *w, int32_t *p) { int x, y; org(w, &x, &y); p[0] -= x; p[1] -= y; return 1; }
U(SetWindowPos, int, w64win *w, void *a, int x, int y, int cx, int cy, uint32_t f) { if (getenv("W64_TRACE")) fprintf(stderr, "win: pos %p %d,%d %dx%d %x\n", w, x, y, cx, cy, f); if (!w || w->msgonly) return 1; NSRect c = [w->win contentRectForFrameRect:w->win.frame]; double H = [NSScreen mainScreen].frame.size.height; if (!(f & 1)) { c.origin.y += c.size.height - cy; c.size = NSMakeSize(cx, cy); } if (!(f & 2)) { c.origin.x = x; c.origin.y = H - y - c.size.height; } NSRect c2 = c; on_main(^{ [w->win setFrame:[w->win frameRectForContentRect:c2] display:YES]; }); if (f & 0x40) w_user32_ShowWindow(w, 5); if (f & 0x80) w_user32_ShowWindow(w, 0); poschanged(w); return 1; }
U(MoveWindow, int, w64win *w, int x, int y, int cx, int cy, int r) { return w_user32_SetWindowPos(w, 0, x, y, cx, cy, 0); }
U(AdjustWindowRect, int, int32_t *r, uint32_t s, int m) { return 1; }
U(AdjustWindowRectEx, int, int32_t *r, uint32_t s, int m, uint32_t e) { return 1; }
static int64_t *slot(w64win *w, int i) { return &w->data[i == -21 ? 0 : i == -6 ? 1 : i >= 0 && i < 40 ? 2 + i / 8 : 7]; }
static int64_t gwl(w64win *w, int i) { if (!w) return 0; return i == -4 ? (int64_t)w->proc : i == -16 ? w->style : i == -20 ? w->ex : *slot(w, i); }
static int64_t swl(w64win *w, int i, int64_t v) { if (!w) return 0; int64_t o = gwl(w, i); if (i == -4) w->proc = (wndproc)v; else if (i == -16) w->style = (uint32_t)v; else if (i == -20) w->ex = (uint32_t)v; else *slot(w, i) = v; return o; }
U(GetWindowLongPtrA, int64_t, w64win *w, int i) { return gwl(w, i); }
U(GetWindowLongPtrW, int64_t, w64win *w, int i) { return gwl(w, i); }
U(SetWindowLongPtrA, int64_t, w64win *w, int i, int64_t v) { return swl(w, i, v); }
U(SetWindowLongPtrW, int64_t, w64win *w, int i, int64_t v) { return swl(w, i, v); }
U(GetWindowLongA, int, w64win *w, int i) { return (int)gwl(w, i); }
U(GetWindowLongW, int, w64win *w, int i) { return (int)gwl(w, i); }
U(SetWindowLongA, int, w64win *w, int i, int v) { return (int)swl(w, i, v); }
U(SetWindowLongW, int, w64win *w, int i, int v) { return (int)swl(w, i, v); }
U(SetWindowTextA, int, w64win *w, const char *t) { NSString *q = [NSString stringWithUTF8String:t ? t : ""]; on_main(^{ w->win.title = q; }); return 1; }
U(SetWindowTextW, int, w64win *w, const uint16_t *t) { char b[256]; NSString *q = [NSString stringWithUTF8String:nrw(t, b, 256)]; on_main(^{ w->win.title = q ? q : @""; }); return 1; }
static int64_t defp(w64win *w, uint32_t m, uint64_t wp, int64_t lp) { if (m == 0x81) return 1; if (m == 0x10) w_user32_DestroyWindow(w); if (m == 0x14) return 1; return 0; }
U(DefWindowProcA, int64_t, w64win *w, uint32_t m, uint64_t wp, int64_t lp) { return defp(w, m, wp, lp); }
U(DefWindowProcW, int64_t, w64win *w, uint32_t m, uint64_t wp, int64_t lp) { return defp(w, m, wp, lp); }
static int take(msg64 *o, w64win *w, uint32_t lo, uint32_t hi, int rm) { uint32_t me = self(); pthread_mutex_lock(&g_m); for (uint32_t i = g_qr; i != g_qw; i++) { msg64 x = g_q[i % 4096]; if ((g_qt[i % 4096] && g_qt[i % 4096] != me) || (w && x.h != w && w != (w64win *)-1) || ((lo || hi) && (x.m < lo || x.m > hi))) continue; *o = x; if (rm) { for (uint32_t j = i; j != g_qr; j--) { g_q[j % 4096] = g_q[(j - 1) % 4096]; g_qt[j % 4096] = g_qt[(j - 1) % 4096]; } g_qr++; } pthread_mutex_unlock(&g_m); return 1; } int q = g_quit_t == me ? g_quit : -1; if (q >= 0) { memset(o, 0, sizeof *o); o->m = 0x12; o->w = q; if (rm) g_quit = -1; } pthread_mutex_unlock(&g_m); return q >= 0; }
static int peek(msg64 *o, w64win *w, uint32_t lo, uint32_t hi, uint32_t rm) { pump(0); return take(o, w, lo, hi, rm & 1) || ((!lo || (lo <= 0x113 && hi >= 0x113)) && due(o, w)); }
static int get(msg64 *o, w64win *w, uint32_t lo, uint32_t hi) { drain(); while (!take(o, w, lo, hi, 1) && !((!lo || (lo <= 0x113 && hi >= 0x113)) && due(o, w))) pump(1); return o->m != 0x12; }
U(PeekMessageA, int, msg64 *o, w64win *w, uint32_t a, uint32_t b, uint32_t r) { return peek(o, w, a, b, r); }
U(PeekMessageW, int, msg64 *o, w64win *w, uint32_t a, uint32_t b, uint32_t r) { return peek(o, w, a, b, r); }
U(GetMessageA, int, msg64 *o, w64win *w, uint32_t a, uint32_t b) { return get(o, w, a, b); }
U(GetMessageW, int, msg64 *o, w64win *w, uint32_t a, uint32_t b) { return get(o, w, a, b); }
U(DispatchMessageA, int64_t, msg64 *m) { if (m->m == 0x113 && m->l) { ((WINAPI64 void (*)(void *, uint32_t, uint64_t, uint32_t))m->l)(m->h, 0x113, m->w, m->t); return 0; } return wsend(m->h, m->m, m->w, m->l); }
U(DispatchMessageW, int64_t, msg64 *m) { if (m->m == 0x113 && m->l) { ((WINAPI64 void (*)(void *, uint32_t, uint64_t, uint32_t))m->l)(m->h, 0x113, m->w, m->t); return 0; } return wsend(m->h, m->m, m->w, m->l); }
U(TranslateMessage, int, msg64 *m) { if (m->m != 0x100) return 0; uint32_t k = (uint32_t)m->w; int sh = g_key[0x10] != 0; uint32_t c = k >= 'A' && k <= 'Z' ? (sh ? k : k + 32) : k >= '0' && k <= '9' ? (sh ? ")!@#$%^&*("[k - '0'] : k) : k == 0x20 || k == 8 || k == 13 || k == 27 || k == 9 ? k : 0; if (!c) { static const char *t = "\xba;:\xbb=+\xbc,<\xbd-_\xbe.>\xbf/?\xc0`~\xdb[{\xdc\\|\xdd]}\xde'\""; for (int i = 0; t[i]; i += 3) if ((uint8_t)t[i] == k) c = t[i + 1 + sh]; } if (c) post(m->h, 0x102, c, m->l); return c != 0; }
U(PostMessageA, int, w64win *w, uint32_t m, uint64_t a, int64_t b) { post(w, m, a, b); return 1; }
U(PostMessageW, int, w64win *w, uint32_t m, uint64_t a, int64_t b) { post(w, m, a, b); return 1; }
U(SendMessageA, int64_t, w64win *w, uint32_t m, uint64_t a, int64_t b) { return wsend(w, m, a, b); }
U(SendMessageW, int64_t, w64win *w, uint32_t m, uint64_t a, int64_t b) { return wsend(w, m, a, b); }
U(PostQuitMessage, void, int c) { g_quit_t = self(); g_quit = c; }
U(GetAsyncKeyState, int16_t, int k) { pump(0); return g_key[k & 255] ? (int16_t)0x8000 : 0; }
U(GetKeyState, int16_t, int k) { return g_key[k & 255] ? (int16_t)0x8000 : 0; }
U(GetKeyboardState, int, uint8_t *o) { memcpy(o, g_key, 256); return 1; }
U(GetCursorPos, int, int32_t *p) { NSPoint m = [NSEvent mouseLocation]; p[0] = m.x; p[1] = [NSScreen mainScreen].frame.size.height - m.y; return 1; }
U(SetCursorPos, int, int x, int y) { CGWarpMouseCursorPosition(CGPointMake(x, y)); CGAssociateMouseAndMouseCursorPosition(true); return 1; }
U(ShowCursor, int, int s) { static int c; c += s ? 1 : -1; if (c < 0 && !g_hide) { on_main(^{ [NSCursor hide]; }); g_hide = 1; } if (c >= 0 && g_hide) { on_main(^{ [NSCursor unhide]; }); g_hide = 0; } return c; }
U(SetCursor, void *, void *c) { return 0; }
U(LoadCursorA, void *, void *i, void *n) { return (void *)1; }
U(LoadCursorW, void *, void *i, void *n) { return (void *)1; }
U(LoadIconA, void *, void *i, void *n) { return (void *)1; }
U(LoadIconW, void *, void *i, void *n) { return (void *)1; }
U(ClipCursor, int, const int32_t *r) { CGAssociateMouseAndMouseCursorPosition(r == 0); return 1; }
U(SetCapture, void *, void *w) { return 0; }
U(ReleaseCapture, int, void) { return 1; }
U(SetFocus, void *, w64win *w) { g_focus = w; return 0; }
U(GetFocus, void *, void) { return g_focus; }
U(GetActiveWindow, void *, void) { return g_focus; }
U(GetForegroundWindow, void *, void) { return g_focus; }
U(SetForegroundWindow, int, void *w) { on_main(^{ [NSApp activateIgnoringOtherApps:YES]; }); return 1; }
U(GetDesktopWindow, void *, void) { return 0; }
U(GetSystemMetrics, int, int i) { NSSize s = [NSScreen mainScreen].frame.size; return i == 0 || i == 78 ? s.width : i == 1 || i == 79 ? s.height : i == 80 ? 1 : i == 19 ? 1 : i == 43 ? 3 : 0; }
U(MessageBoxA, int, void *w, const char *t, const char *c, uint32_t f) { fprintf(stderr, "w64: MessageBox [%s] %s\n", c ? c : "", t ? t : ""); return 1; }
U(MessageBoxW, int, void *w, const uint16_t *t, const uint16_t *c, uint32_t f) { char a[512], b[128]; fprintf(stderr, "w64: MessageBox [%s] %s\n", nrw(c, b, 128), nrw(t, a, 512)); return 1; }
U(RegisterRawInputDevices, int, const uint8_t *d, uint32_t n, uint32_t sz) { for (uint32_t i = 0; i < n; i++, d += sz) { uint16_t u = *(uint16_t *)(d + 2); uint32_t rm = *(uint32_t *)(d + 4) & 1; int b = u == 2 ? 1 : u == 6 ? 2 : 0; if (rm) g_raw &= ~b; else g_raw |= b; } return 1; }
U(GetRawInputData, uint32_t, uint64_t h, uint32_t cmd, uint8_t *o, uint32_t *n, uint32_t hs) { uint32_t i = (uint32_t)(h - 0x1000) & 255, k = g_rawq[i].kind, need = cmd == 0x10000005 ? 24 : k ? 40 : 48; if (!o) { *n = need; return 0; } if (*n < need) return ~0u; memset(o, 0, need); uint32_t hd[2] = {k ? 1 : 0, k ? 40 : 48}; memcpy(o, hd, 8); o[8] = 1; if (need == 24) return 24;
    if (k) { uint16_t v[4] = {g_rawq[i].scan & 0xff, (g_rawq[i].up ? 1 : 0) | (g_rawq[i].scan >> 8 ? 2 : 0), 0, g_rawq[i].vk}; memcpy(o + 24, v, 8); uint32_t m = g_rawq[i].up ? 0x101 : 0x100; memcpy(o + 32, &m, 4); } else { uint16_t f[2] = {g_rawq[i].btn, g_rawq[i].wheel}; memcpy(o + 28, f, 4); memcpy(o + 36, &g_rawq[i].dx, 4); memcpy(o + 40, &g_rawq[i].dy, 4); } return need; }
W64(XINPUT1_3, XInputGetState, uint32_t, uint32_t i, void *s) { return 1167; }
W64(XINPUT1_4, XInputGetState, uint32_t, uint32_t i, void *s) { return 1167; }
/* ---- second group: displays, properties, cursors, clipboard, timers */
#define CX1 ((int)[NSScreen mainScreen].frame.size.width)
#define CY1 ((int)[NSScreen mainScreen].frame.size.height)
U(EnumDisplayMonitors, int, void *dc, void *clip, WINAPI64 int (*f)(void *, void *, int32_t *, int64_t), int64_t l) { int32_t r[4] = {0, 0, CX1, CY1}; return f((void *)0x77, 0, r, l); }
static void minfo(uint8_t *o, int wide) { int32_t r[4] = {0, 0, CX1, CY1}; memcpy(o + 4, r, 16); memcpy(o + 20, r, 16); uint32_t one = 1; memcpy(o + 36, &one, 4); uint32_t n; memcpy(&n, o, 4); if (wide && n >= 104) { const char *s = "\\\\.\\DISPLAY1"; uint16_t *d = (uint16_t *)(o + 40); while ((*d++ = *s++)) ; } else if (!wide && n >= 72) strcpy((char *)o + 40, "\\\\.\\DISPLAY1"); }
U(GetMonitorInfoW, int, void *m, uint8_t *o) { minfo(o, 1); return 1; }
U(GetMonitorInfoA, int, void *m, uint8_t *o) { minfo(o, 0); return 1; }
U(MonitorFromWindow, void *, void *w, uint32_t f) { return (void *)0x77; }
U(MonitorFromPoint, void *, uint64_t p, uint32_t f) { return (void *)0x77; }
U(MonitorFromRect, void *, void *r, uint32_t f) { return (void *)0x77; }
U(EnumDisplayDevicesW, int, const void *d, uint32_t i, uint8_t *o, uint32_t f) { if (i) return 0; memset(o + 4, 0, 836); const char *s = "\\\\.\\DISPLAY1"; for (int k = 0; s[k]; k++) ((uint16_t *)(o + 4))[k] = s[k]; s = "Mac display"; for (int k = 0; s[k]; k++) ((uint16_t *)(o + 68))[k] = s[k]; uint32_t st = 5; memcpy(o + 324, &st, 4); return 1; }
static int devmode(uint32_t i, uint8_t *o) { static const int m[][2] = {{0, 0}, {640, 480}, {800, 600}, {1024, 768}, {1280, 720}, {1280, 1024}, {1600, 900}, {1920, 1080}}; int w = CX1, h = CY1; if (i < 0xfffffffe && i) { if (i > 7) return 0; w = m[i][0]; h = m[i][1]; } memset(o, 0, 220); uint16_t z = 220; memcpy(o + 68, &z, 2); uint32_t fl = 0x5c0000; memcpy(o + 72, &fl, 4); uint32_t v[5] = {32, (uint32_t)w, (uint32_t)h, 0, 60}; memcpy(o + 168, v, 20); return 1; }
U(EnumDisplaySettingsW, int, const void *d, uint32_t i, uint8_t *o) { return devmode(i, o); }
U(EnumDisplaySettingsExW, int, const void *d, uint32_t i, uint8_t *o, uint32_t f) { return devmode(i, o); }
U(ChangeDisplaySettingsExW, int, const void *d, void *m, void *w, uint32_t f, void *l) { return 0; }
static struct { void *w; char n[48]; void *v; } g_prop[64];
U(SetPropW, int, void *w, const uint16_t *n, void *v) { char b[48]; nrw(n, b, 48); int f = -1; for (int i = 0; i < 64; i++) { if (g_prop[i].w == w && !strcmp(g_prop[i].n, b)) { g_prop[i].v = v; return 1; } if (!g_prop[i].w && f < 0) f = i; } if (f < 0) return 0; g_prop[f].w = w; strcpy(g_prop[f].n, b); g_prop[f].v = v; return 1; }
U(GetPropW, void *, void *w, const uint16_t *n) { char b[48]; nrw(n, b, 48); for (int i = 0; i < 64; i++) if (g_prop[i].w == w && !strcmp(g_prop[i].n, b)) return g_prop[i].v; return 0; }
U(RemovePropW, void *, void *w, const uint16_t *n) { char b[48]; nrw(n, b, 48); for (int i = 0; i < 64; i++) if (g_prop[i].w == w && !strcmp(g_prop[i].n, b)) { g_prop[i].w = 0; return g_prop[i].v; } return 0; }
U(CallWindowProcW, int64_t, wndproc p, w64win *w, uint32_t m, uint64_t a, int64_t b) { return p ? p(w, m, a, b) : 0; }
U(GetClassInfoExW, int, void *i, void *n, void *o) { return 0; }
U(MapVirtualKeyW, uint32_t, uint32_t c, uint32_t t) { for (int i = 0; i < 128; i++) { if (t == 0 && km[i][0] == c) return km[i][1] & 0xff; if ((t == 1 || t == 3) && (km[i][1] & 0xff) == c && !(km[i][1] >> 8)) return km[i][0]; } return t == 2 ? c : 0; }
U(GetKeyboardLayout, void *, uint32_t t) { return (void *)0x4090409; }
U(ToUnicode, int, uint32_t k, uint32_t s, void *st, uint16_t *o, int n, uint32_t f) { if (n < 1) return 0; if (k >= 'A' && k <= 'Z') o[0] = k + 32; else if (k >= '0' && k <= '9') o[0] = k; else { o[0] = 0; return 0; } return 1; }
static void lfont(uint8_t *l) { memset(l, 0, 92); int32_t v[5] = {-12, 0, 0, 0, 400}; memcpy(l, v, 20); l[27] = 0x22; static const char a[] = "Arial"; for (int i = 0; i < 5; i++) l[28 + 2 * i] = a[i]; }
U(SystemParametersInfoW, int, uint32_t a, uint32_t b, uint8_t *p, uint32_t f) { if (!p) return 0; int32_t w = [NSScreen mainScreen].frame.size.width, h = [NSScreen mainScreen].frame.size.height; switch (a) { case 0x30: { int32_t r[4] = {0, 25, w, h}; memcpy(p, r, 16); return 1; } case 0x1f: lfont(p); return 1; case 0x29: { int32_t v[6] = {504, 1, 17, 17, 36, 22}; uint32_t n; memcpy(&n, p, 4); if (n < 500) return 0; memset(p + 4, 0, n - 4); memcpy(p + 4, v + 1, 20); int32_t sm[2] = {22, 22}; memcpy(p + 116, sm, 8); memcpy(p + 216, sm, 8); lfont(p + 24); lfont(p + 124); lfont(p + 224); lfont(p + 316); lfont(p + 408); return 1; } case 0x68: { uint32_t v = 3; memcpy(p, &v, 4); return 1; } case 0x46: case 0x42: return 0; } return 0; }
static uint32_t regmsg(const char *n) { static char *t[512]; static int k; pthread_mutex_lock(&g_m); int i = 0; for (; i < k; i++) if (!strcmp(t[i], n)) break; if (i == k && k < 512) t[k++] = strdup(n); pthread_mutex_unlock(&g_m); return 0xc100 + i; }
U(RegisterWindowMessageA, uint32_t, const char *n) { return regmsg(n); }
U(RegisterWindowMessageW, uint32_t, const uint16_t *n) { char b[256]; return regmsg(nrw(n, b, 256)); }
U(IsWindowEnabled, int, void *w) { return 1; }
U(GetCapture, void *, void) { return 0; }
U(GetCaretBlinkTime, uint32_t, void) { return 530; }
U(IsChild, int, void *a, void *b) { return 0; }
U(GetKeyboardLayoutList, int, int n, void **o) { if (n > 0) o[0] = (void *)0x04090409; return 1; }
U(GetClassNameW, int, w64win *w, uint16_t *o, int n) { int i = 0; for (; w && w->cls[i] && i < n - 1; i++) o[i] = w->cls[i]; if (n) o[i] = 0; return i; }
U(WindowFromPoint, void *, uint64_t pt) { int x = (int)pt, y = (int)(pt >> 32); __block void *r = 0; on_main(^{ NSInteger n = [NSWindow windowNumberAtPoint:NSMakePoint(x, [NSScreen mainScreen].frame.size.height - y) belowWindowWithWindowNumber:0]; for (int i = 0; i < g_nw; i++) if (g_w[i] && g_w[i]->win && g_w[i]->win.windowNumber == n) r = g_w[i]; }); return r; }
#define NON(n) U(n, uint64_t, void) { return 0; }
#define YES1(n) U(n, uint64_t, void) { return 1; }
NON(GetClassInfoW) NON(SetClipboardViewer) NON(ChangeClipboardChain) NON(GetSystemMenu) NON(EnableMenuItem) NON(AppendMenuW) NON(InsertMenuW) NON(ModifyMenuW) NON(RemoveMenu) NON(SetMenu) NON(DrawMenuBar) NON(CreateMenu) NON(CreatePopupMenu) NON(DestroyMenu) NON(SetMenuItemInfoW) NON(GetMenuItemInfoW) NON(TrackPopupMenu) NON(TrackPopupMenuEx) NON(IsHungAppWindow) NON(IsTouchWindow) NON(RegisterTouchWindow) NON(UnregisterTouchWindow) NON(GetTouchInputInfo) NON(CloseTouchInputHandle) NON(RegisterPowerSettingNotification) NON(UnregisterPowerSettingNotification) NON(GetCursor) NON(GetCursorInfo) NON(GetIconInfo) NON(DrawIconEx) NON(FindWindowA) NON(ChildWindowFromPointEx) NON(GetClipboardFormatNameW) NON(ToAscii) NON(EnumWindows)
YES1(CreateCaret) YES1(DestroyCaret) YES1(HideCaret) YES1(ShowCaret) YES1(SetCaretPos) YES1(ChangeWindowMessageFilterEx) YES1(CreateCursor)
U(SystemParametersInfoA, int, uint32_t a, uint32_t b, void *p, uint32_t f) { return 0; }
U(RegisterDeviceNotificationW, void *, void *w, void *f, uint32_t n) { return (void *)1; }
U(UnregisterDeviceNotification, int, void *h) { return 1; }
U(GetWindowThreadProcessId, uint32_t, w64win *w, uint32_t *p) { if (p) *p = getpid(); return w ? w->tid : 0; }
U(AttachThreadInput, int, uint32_t a, uint32_t b, int c) { return 1; }
U(SetActiveWindow, void *, void *w) { return 0; }
U(GetMessageTime, int, void) { return (int)(clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1000000); }
U(GetMessageExtraInfo, int64_t, void) { return 0; }
U(GetDoubleClickTime, uint32_t, void) { return 500; }
U(GetClipboardSequenceNumber, uint32_t, void) { return (uint32_t)[NSPasteboard generalPasteboard].changeCount; }
U(IsClipboardFormatAvailable, int, uint32_t f) { return f == 13 && [[NSPasteboard generalPasteboard] availableTypeFromArray:@[NSPasteboardTypeString]] != nil; }
U(OpenClipboard, int, void *w) { return 1; }
U(SetTimer, uint64_t, w64win *w, uint64_t i, uint32_t ms, void *f) { pthread_mutex_lock(&g_m); int k = -1; for (int j = 0; j < 256; j++) { if (g_tm[j].ms && w && g_tm[j].w == w && g_tm[j].id == i) { k = j; break; } if (!g_tm[j].ms && k < 0) k = j; } if (k < 0) { pthread_mutex_unlock(&g_m); return 0; } if (!w) i = ++g_tid; if (ms < 10) ms = 10; g_tm[k].w = w; g_tm[k].id = i; g_tm[k].tid = w ? w->tid : self(); g_tm[k].f = f; g_tm[k].due = nowms() + ms; g_tm[k].ms = ms; pthread_mutex_unlock(&g_m); return i ? i : 1; }
U(KillTimer, int, w64win *w, uint64_t i) { pthread_mutex_lock(&g_m); int n = 0; for (int j = 0; j < 256; j++) if (g_tm[j].ms && g_tm[j].w == w && g_tm[j].id == i) { g_tm[j].ms = 0; n = 1; } pthread_mutex_unlock(&g_m); return n; }
U(GetMenu, void *, void *w) { return 0; }
U(GetClipCursor, int, int32_t *r) { r[0] = r[1] = 0; r[2] = CX1; r[3] = CY1; return 1; }
U(PtInRect, int, const int32_t *r, uint64_t p) { int x = (int)p, y = (int)(p >> 32); return x >= r[0] && x < r[2] && y >= r[1] && y < r[3]; }
U(IntersectRect, int, int32_t *o, const int32_t *a, const int32_t *b) { o[0] = a[0] > b[0] ? a[0] : b[0]; o[1] = a[1] > b[1] ? a[1] : b[1]; o[2] = a[2] < b[2] ? a[2] : b[2]; o[3] = a[3] < b[3] ? a[3] : b[3]; return o[0] < o[2] && o[1] < o[3]; }
U(InvalidateRect, int, w64win *w, void *r, int e) { if (w) post(w, 0xf, 0, 0); return 1; }
U(ValidateRect, int, void *w, void *r) { return 1; }
U(GetUpdateRect, int, w64win *w, int32_t *r, int e) { if (!w || !w->shown) return 0; if (r) { NSSize z = w->win.contentView.bounds.size; r[0] = r[1] = 0; r[2] = z.width; r[3] = z.height; } return 1; }
U(TrackMouseEvent, int, void *t) { return 1; }
U(SetWindowsHookExW, void *, int i, void *f, void *m, uint32_t t) { return (void *)1; }
U(UnhookWindowsHookEx, int, void *h) { return 1; }
U(CallNextHookEx, int64_t, void *h, int c, uint64_t w, int64_t l) { return 0; }
U(GetRawInputDeviceList, uint32_t, void *l, uint32_t *n, uint32_t s) { *n = 0; return 0; }
U(GetWindowTextLengthW, int, w64win *w) { return (int)w->win.title.length; }
U(GetWindowTextW, int, w64win *w, uint16_t *o, int n) { NSString *t = w->win.title; int k = (int)t.length; if (k > n - 1) k = n - 1; for (int i = 0; i < k; i++) o[i] = [t characterAtIndex:i]; if (n) o[k] = 0; return k; }
U(CreateIconIndirect, void *, void *i) { return (void *)1; }
U(CreateIconFromResource, void *, void *p, uint32_t n, int i, uint32_t v) { return (void *)1; }
U(DestroyIcon, int, void *i) { return 1; }
U(DestroyCursor, int, void *i) { return 1; }
U(CopyImage, void *, void *h, uint32_t t, int x, int y, uint32_t f) { return (void *)1; }
U(LoadImageW, void *, void *i, void *n, uint32_t t, int x, int y, uint32_t f) { return (void *)1; }
U(SetLayeredWindowAttributes, int, w64win *w, uint32_t c, uint8_t a, uint32_t f) { if (f & 2) on_main(^{ w->win.alphaValue = a / 255.0; }); return 1; }
U(SetWindowRgn, int, void *w, void *r, int d) { return 1; }
U(FlashWindowEx, int, void *i) { return 0; }
static int mine(void) { uint32_t me = self(); int r = 0; pthread_mutex_lock(&g_m); for (uint32_t i = g_qr; i != g_qw; i++) if (!g_qt[i % 4096] || g_qt[i % 4096] == me) { r = 1; break; } if (g_quit >= 0 && g_quit_t == me) r = 1; for (sreq *q = g_sr; q; q = q->next) if (q->w->tid == me) r = 1; uint64_t t = nowms(); for (int i = 0; i < 256; i++) if (g_tm[i].ms && g_tm[i].tid == me && t >= g_tm[i].due) r = 1; pthread_mutex_unlock(&g_m); return r; }
static uint32_t msgwait(uint32_t n, void **h, int all, uint32_t ms) { void *w64_native_fn(const char *, const char *); WINAPI64 uint32_t (*wf)(uint32_t, void **, int, uint32_t) = w64_native_fn("KERNEL32.dll", "WaitForMultipleObjects"); uint64_t t = ms == ~0u ? ~0ull : nowms() + ms; for (;;) { if (mine()) return n; if (n) { uint32_t r = wf(n, h, all, 5); if (r != 258) return r; } else { pthread_mutex_lock(&g_m); qwait(5); pthread_mutex_unlock(&g_m); } if (nowms() >= t) return mine() ? n : 258; } }
U(MsgWaitForMultipleObjects, uint32_t, uint32_t n, void **h, int a, uint32_t ms, uint32_t m) { return msgwait(n, h, a, ms); }
U(MsgWaitForMultipleObjectsEx, uint32_t, uint32_t n, void **h, uint32_t ms, uint32_t m, uint32_t f) { return msgwait(n, h, f & 1, ms); }
U(GetQueueStatus, uint32_t, uint32_t f) { return mine() ? f << 16 | f : 0; }
U(PostThreadMessageW, int, uint32_t t, uint32_t m, uint64_t a, int64_t b) { postt(t, 0, m, a, b); return 1; }
U(PostThreadMessageA, int, uint32_t t, uint32_t m, uint64_t a, int64_t b) { postt(t, 0, m, a, b); return 1; }
U(IsWindowUnicode, int, void *w) { return 1; }
U(GetWindow, void *, void *w, uint32_t c) { return 0; }
U(GetParent, void *, void *w) { return 0; }
U(SetCursorA, int, void *c) { return 0; }

U(DialogBoxIndirectParamW, int64_t, void *i, void *t, void *w, void *f, int64_t l) { fprintf(stderr, "w64: dialog box not shown\n"); return -1; }
U(DrawTextW, int, void *d, void *t, int n, void *r, uint32_t f) { return 14; }
U(RegisterClipboardFormatW, uint32_t, void *n) { return 0xc200; }
U(GetWindowPlacement, int, w64win *w, uint8_t *o) { memset(o + 4, 0, 40); o[8] = 1; int32_t q[4]; w_user32_GetWindowRect(w, q); memcpy(o + 28, q, 16); return 1; }
U(SetWindowPlacement, int, w64win *w, const uint8_t *p) { int32_t sc, q[4]; memcpy(&sc, p + 8, 4); memcpy(q, p + 28, 16); if (q[2] > q[0] && q[3] > q[1]) w_user32_SetWindowPos(w, 0, q[0], q[1], q[2] - q[0], q[3] - q[1], 4); w_user32_ShowWindow(w, sc); return 1; }
U(IsZoomed, int, void *w) { return 0; }
U(SetRect, int, int32_t *r, int a, int b, int c, int d) { r[0] = a; r[1] = b; r[2] = c; r[3] = d; return 1; }
U(SetRectEmpty, int, int32_t *r) { memset(r, 0, 16); return 1; }
U(IsRectEmpty, int, const int32_t *r) { return r[2] <= r[0] || r[3] <= r[1]; }
U(OffsetRect, int, int32_t *r, int x, int y) { r[0] += x; r[2] += x; r[1] += y; r[3] += y; return 1; }
U(EnableWindow, int, void *w, int e) { return 0; }
static const uint32_t g_sysc[31] = {0xc8c8c8, 0, 0xd1b499, 0xdbcdbf, 0xf0f0f0, 0xffffff, 0x646464, 0, 0, 0, 0xb4b4b4, 0xfcf7f4, 0xababab, 0xd77800, 0xffffff, 0xf0f0f0, 0xa0a0a0, 0x6d6d6d, 0, 0, 0xffffff, 0x696969, 0xe3e3e3, 0, 0xe1ffff, 0, 0xcc6600, 0xead1b9, 0xf2e4d7, 0xd77800, 0xf0f0f0};
U(GetSysColor, uint32_t, int i) { return i >= 0 && i < 31 ? g_sysc[i] : 0; }
U(GetSysColorBrush, void *, int i) { return 0; }
U(wsprintfA, int, char *o, const char *f, ...) { *o = 0; return 0; }
U(SetProcessDPIAware, int, void) { return 1; }
U(GetDpiForWindow, uint32_t, void *w) { return 96; }
U(GetDpiForSystem, uint32_t, void) { return 96; }
U(MapVirtualKeyA, uint32_t, uint32_t c, uint32_t t) { return w_user32_MapVirtualKeyW(c, t); }
U(MessageBeep, int, uint32_t t) { return 1; }
U(GetAncestor, void *, void *w, uint32_t f) { return w; }
U(FindWindowW, void *, void *c, void *t) { return 0; }
U(RedrawWindow, int, void *w, void *r, void *g, uint32_t f) { post(w, 0xf, 0, 0); return 1; }
