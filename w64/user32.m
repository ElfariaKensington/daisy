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
typedef struct w64win { NSWindow *win; wndproc proc; int64_t data[8]; uint32_t style, ex; char title[256], cls[64]; int shown; } w64win;
static struct { char n[64]; wndproc p; } g_cls[64]; static int g_ncls; static w64win *g_w[32]; static int g_nw; static msg64 g_q[4096]; static uint32_t g_qr, g_qw; static pthread_mutex_t g_m = PTHREAD_MUTEX_INITIALIZER; static int g_quit = -1; static uint8_t g_key[256]; static double g_mx, g_my; static int g_hide, g_raw; static w64win *g_focus;
static struct { int32_t dx, dy; uint32_t btn, wheel, vk, scan, up, kind; } g_rawq[256]; static uint32_t g_rawn;
#define U(n, r, ...) W64(user32, n, r, __VA_ARGS__)
#define BOTH(n, r, args, body) W64(user32, n##A, r, args) body W64(user32, n##W, r, args) body
static void post(w64win *w, uint32_t m, uint64_t wp, int64_t lp) { pthread_mutex_lock(&g_m); if (g_qw - g_qr < 4096) { msg64 *x = &g_q[g_qw++ % 4096]; x->h = w; x->m = m; x->w = wp; x->l = lp; x->t = (uint32_t)(clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1000000); x->x = (int)g_mx; x->y = (int)g_my; } pthread_mutex_unlock(&g_m); }
static int64_t wsend(w64win *w, uint32_t m, uint64_t wp, int64_t lp) { return w && w->proc ? w->proc(w, m, wp, lp) : 0; }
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
static w64win *of(NSWindow *n) { for (int i = 0; i < g_nw; i++) if (g_w[i] && g_w[i]->win == n) return g_w[i]; return 0; }
static void pump(int wait) {
    if (!pthread_main_np()) { if (wait) usleep(1000); return; }
    @autoreleasepool { NSEvent *e; NSDate *until = wait ? [NSDate dateWithTimeIntervalSinceNow:0.02] : nil;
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
static int reg(const char *n, wndproc p) { if (g_ncls == 64) return 0; snprintf(g_cls[g_ncls].n, 64, "%s", n); g_cls[g_ncls].p = p; return 0xc000 + g_ncls++; }
static const char *nrw(const uint16_t *w, char *b, int n) { int i = 0; for (; w && w[i] && i < n - 1; i++) b[i] = (char)w[i]; b[i] = 0; return b; }
U(RegisterClassExA, uint16_t, const uint64_t *c) { return reg((char *)c[8], (wndproc)c[1]); }
U(RegisterClassExW, uint16_t, const uint64_t *c) { char b[64]; return reg(nrw((uint16_t *)c[8], b, 64), (wndproc)c[1]); }
U(RegisterClassA, uint16_t, const uint64_t *c) { return reg((char *)c[8], (wndproc)c[1]); }
U(RegisterClassW, uint16_t, const uint64_t *c) { char b[64]; return reg(nrw((uint16_t *)c[8], b, 64), (wndproc)c[1]); }
U(UnregisterClassA, int, void *a, void *b) { return 1; }
U(UnregisterClassW, int, void *a, void *b) { return 1; }
/* Windows activates a window when its program shows it; macOS may delay or refuse focus, and then no key event arrives */
static void showwin(w64win *o) { [NSApp activateIgnoringOtherApps:YES]; [o->win makeKeyAndOrderFront:nil]; o->shown = 1; g_focus = o; if (!o->win.isKeyWindow) { post(o, 0x1c, 1, 0); post(o, 6, 1, 0); post(o, 7, 0, 0); } }
static w64win *mkwin(const char *cls, uint64_t atom, const char *title, uint32_t ex, uint32_t style, int x, int y, int w, int h, void *inst, void *param) {
    w64win *o = calloc(1, sizeof *o); for (int i = 0; i < g_ncls; i++) if (atom ? atom == 0xc000u + i : !strcasecmp(g_cls[i].n, cls)) o->proc = g_cls[i].p; if (!o->proc) { free(o); return 0; }
    @autoreleasepool { [NSApplication sharedApplication]; static int once; if (!once++) { [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular]; [NSApp finishLaunching]; }
    if (w == (int)0x80000000 || w <= 0) w = 1280; if (h == (int)0x80000000 || h <= 0) h = 720; int cap = (style & 0xc00000) == 0xc00000; NSRect f = NSMakeRect(0, 0, w, h); NSRect sf = [NSScreen mainScreen].frame; if (x == (int)0x80000000) { x = 60; y = 60; }
    o->win = [[W64Win alloc] initWithContentRect:NSMakeRect(x, sf.size.height - y - h, w, h) styleMask:cap ? NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable : NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO]; W64View *v = [[W64View alloc] initWithFrame:f]; v.wantsLayer = YES; o->win.contentView = v; o->win.releasedWhenClosed = NO; o->win.acceptsMouseMovedEvents = YES; o->win.title = [NSString stringWithUTF8String:title ? title : ""]; W64Del *d = [W64Del new]; d->w = o; o->win.delegate = d; }
    o->style = style; o->ex = ex; if (g_nw < 32) g_w[g_nw++] = o;
    uint64_t cs[10] = {(uint64_t)param, (uint64_t)inst, 0, 0, (uint64_t)(uint32_t)w << 32 | (uint32_t)h, 0, style, 0, 0, ex}; if (!wsend(o, 0x81, 0, (int64_t)cs) || wsend(o, 1, 0, (int64_t)cs) == -1) return 0; post(o, 5, 0, (int64_t)h << 16 | w); if (style & 0x10000000) showwin(o); return o; }
U(CreateWindowExA, w64win *, uint32_t ex, const char *c, const char *t, uint32_t st, int x, int y, int w, int h, void *p, void *m, void *i, void *pr) { return mkwin((uint64_t)c < 0x10000 ? 0 : c, (uint64_t)c < 0x10000 ? (uint64_t)c : 0, t, ex, st, x, y, w, h, i, pr); }
U(CreateWindowExW, w64win *, uint32_t ex, const uint16_t *c, const uint16_t *t, uint32_t st, int x, int y, int w, int h, void *p, void *m, void *i, void *pr) { char a[64], b[256]; int at = (uint64_t)c < 0x10000; return mkwin(at ? 0 : nrw(c, a, 64), at ? (uint64_t)c : 0, nrw(t, b, 256), ex, st, x, y, w, h, i, pr); }
NSView *w64_view(void *h) { return ((w64win *)h)->win.contentView; }
U(ShowWindow, int, w64win *w, int c) { int was = w->shown; if (c) showwin(w); else { [w->win orderOut:nil]; w->shown = 0; } return was; }
U(DestroyWindow, int, w64win *w) { wsend(w, 2, 0, 0); [w->win orderOut:nil]; for (int i = 0; i < g_nw; i++) if (g_w[i] == w) g_w[i] = 0; if (g_focus == w) g_focus = 0; return 1; }
U(UpdateWindow, int, void *w) { return 1; }
U(IsWindow, int, w64win *w) { for (int i = 0; i < g_nw; i++) if (w && g_w[i] == w) return 1; return 0; }
U(IsWindowVisible, int, w64win *w) { return w && w->shown; }
U(IsIconic, int, w64win *w) { return w && w->win.miniaturized; }
U(GetClientRect, int, w64win *w, int32_t *r) { NSSize s = w->win.contentView.bounds.size; r[0] = r[1] = 0; r[2] = s.width; r[3] = s.height; return 1; }
static void org(w64win *w, int *x, int *y) { NSRect c = [w->win contentRectForFrameRect:w->win.frame]; *x = c.origin.x; *y = [NSScreen mainScreen].frame.size.height - c.origin.y - c.size.height; }
U(GetWindowRect, int, w64win *w, int32_t *r) { int x, y; org(w, &x, &y); NSSize s = w->win.contentView.bounds.size; r[0] = x; r[1] = y; r[2] = x + s.width; r[3] = y + s.height; return 1; }
U(ClientToScreen, int, w64win *w, int32_t *p) { int x, y; org(w, &x, &y); p[0] += x; p[1] += y; return 1; }
U(ScreenToClient, int, w64win *w, int32_t *p) { int x, y; org(w, &x, &y); p[0] -= x; p[1] -= y; return 1; }
U(SetWindowPos, int, w64win *w, void *a, int x, int y, int cx, int cy, uint32_t f) { NSRect c = [w->win contentRectForFrameRect:w->win.frame]; double H = [NSScreen mainScreen].frame.size.height; if (!(f & 1)) { c.origin.y += c.size.height - cy; c.size = NSMakeSize(cx, cy); } if (!(f & 2)) { c.origin.x = x; c.origin.y = H - y - c.size.height; } [w->win setFrame:[w->win frameRectForContentRect:c] display:YES]; if (f & 0x40) w_user32_ShowWindow(w, 5); return 1; }
U(MoveWindow, int, w64win *w, int x, int y, int cx, int cy, int r) { return w_user32_SetWindowPos(w, 0, x, y, cx, cy, 0); }
U(AdjustWindowRect, int, int32_t *r, uint32_t s, int m) { return 1; }
U(AdjustWindowRectEx, int, int32_t *r, uint32_t s, int m, uint32_t e) { return 1; }
static int64_t *slot(w64win *w, int i) { return &w->data[i == -21 ? 0 : i == -6 ? 1 : i >= 0 && i < 40 ? 2 + i / 8 : 7]; }
static int64_t gwl(w64win *w, int i) { return i == -4 ? (int64_t)w->proc : i == -16 ? w->style : i == -20 ? w->ex : *slot(w, i); }
static int64_t swl(w64win *w, int i, int64_t v) { int64_t o = gwl(w, i); if (i == -4) w->proc = (wndproc)v; else if (i == -16) w->style = (uint32_t)v; else if (i == -20) w->ex = (uint32_t)v; else *slot(w, i) = v; return o; }
U(GetWindowLongPtrA, int64_t, w64win *w, int i) { return gwl(w, i); }
U(GetWindowLongPtrW, int64_t, w64win *w, int i) { return gwl(w, i); }
U(SetWindowLongPtrA, int64_t, w64win *w, int i, int64_t v) { return swl(w, i, v); }
U(SetWindowLongPtrW, int64_t, w64win *w, int i, int64_t v) { return swl(w, i, v); }
U(GetWindowLongA, int, w64win *w, int i) { return (int)gwl(w, i); }
U(GetWindowLongW, int, w64win *w, int i) { return (int)gwl(w, i); }
U(SetWindowLongA, int, w64win *w, int i, int v) { return (int)swl(w, i, v); }
U(SetWindowLongW, int, w64win *w, int i, int v) { return (int)swl(w, i, v); }
U(SetWindowTextA, int, w64win *w, const char *t) { w->win.title = [NSString stringWithUTF8String:t]; return 1; }
U(SetWindowTextW, int, w64win *w, const uint16_t *t) { char b[256]; w->win.title = [NSString stringWithUTF8String:nrw(t, b, 256)]; return 1; }
static int64_t defp(w64win *w, uint32_t m, uint64_t wp, int64_t lp) { if (m == 0x81) return 1; if (m == 0x10) w_user32_DestroyWindow(w); if (m == 0x14) return 1; return 0; }
U(DefWindowProcA, int64_t, w64win *w, uint32_t m, uint64_t wp, int64_t lp) { return defp(w, m, wp, lp); }
U(DefWindowProcW, int64_t, w64win *w, uint32_t m, uint64_t wp, int64_t lp) { return defp(w, m, wp, lp); }
static int take(msg64 *o, w64win *w, uint32_t lo, uint32_t hi, int rm) { pthread_mutex_lock(&g_m); for (uint32_t i = g_qr; i != g_qw; i++) { msg64 x = g_q[i % 4096]; if ((w && x.h != w) || ((lo || hi) && (x.m < lo || x.m > hi))) continue; *o = x; if (rm) { for (uint32_t j = i; j != g_qr; j--) g_q[j % 4096] = g_q[(j - 1) % 4096]; g_qr++; } pthread_mutex_unlock(&g_m); return 1; } int q = g_quit; if (q >= 0) { memset(o, 0, sizeof *o); o->m = 0x12; o->w = q; if (rm) g_quit = -1; } pthread_mutex_unlock(&g_m); return q >= 0; }
static int peek(msg64 *o, w64win *w, uint32_t lo, uint32_t hi, uint32_t rm) { pump(0); return take(o, w, lo, hi, rm & 1); }
static int get(msg64 *o, w64win *w, uint32_t lo, uint32_t hi) { while (!take(o, w, lo, hi, 1)) pump(1); return o->m != 0x12; }
U(PeekMessageA, int, msg64 *o, w64win *w, uint32_t a, uint32_t b, uint32_t r) { return peek(o, w, a, b, r); }
U(PeekMessageW, int, msg64 *o, w64win *w, uint32_t a, uint32_t b, uint32_t r) { return peek(o, w, a, b, r); }
U(GetMessageA, int, msg64 *o, w64win *w, uint32_t a, uint32_t b) { return get(o, w, a, b); }
U(GetMessageW, int, msg64 *o, w64win *w, uint32_t a, uint32_t b) { return get(o, w, a, b); }
U(DispatchMessageA, int64_t, msg64 *m) { return wsend(m->h, m->m, m->w, m->l); }
U(DispatchMessageW, int64_t, msg64 *m) { return wsend(m->h, m->m, m->w, m->l); }
U(TranslateMessage, int, msg64 *m) { if (m->m != 0x100) return 0; uint32_t k = (uint32_t)m->w; int sh = g_key[0x10] != 0; uint32_t c = k >= 'A' && k <= 'Z' ? (sh ? k : k + 32) : k >= '0' && k <= '9' ? (sh ? ")!@#$%^&*("[k - '0'] : k) : k == 0x20 || k == 8 || k == 13 || k == 27 || k == 9 ? k : 0; if (!c) { static const char *t = "\xba;:\xbb=+\xbc,<\xbd-_\xbe.>\xbf/?\xc0`~\xdb[{\xdc\\|\xdd]}\xde'\""; for (int i = 0; t[i]; i += 3) if ((uint8_t)t[i] == k) c = t[i + 1 + sh]; } if (c) post(m->h, 0x102, c, m->l); return c != 0; }
U(PostMessageA, int, w64win *w, uint32_t m, uint64_t a, int64_t b) { post(w, m, a, b); return 1; }
U(PostMessageW, int, w64win *w, uint32_t m, uint64_t a, int64_t b) { post(w, m, a, b); return 1; }
U(SendMessageA, int64_t, w64win *w, uint32_t m, uint64_t a, int64_t b) { return wsend(w, m, a, b); }
U(SendMessageW, int64_t, w64win *w, uint32_t m, uint64_t a, int64_t b) { return wsend(w, m, a, b); }
U(PostQuitMessage, void, int c) { g_quit = c; }
U(GetAsyncKeyState, int16_t, int k) { pump(0); return g_key[k & 255] ? (int16_t)0x8000 : 0; }
U(GetKeyState, int16_t, int k) { return g_key[k & 255] ? (int16_t)0x8000 : 0; }
U(GetKeyboardState, int, uint8_t *o) { memcpy(o, g_key, 256); return 1; }
U(GetCursorPos, int, int32_t *p) { NSPoint m = [NSEvent mouseLocation]; p[0] = m.x; p[1] = [NSScreen mainScreen].frame.size.height - m.y; return 1; }
U(SetCursorPos, int, int x, int y) { CGWarpMouseCursorPosition(CGPointMake(x, y)); CGAssociateMouseAndMouseCursorPosition(true); return 1; }
U(ShowCursor, int, int s) { static int c; c += s ? 1 : -1; if (c < 0 && !g_hide) { [NSCursor hide]; g_hide = 1; } if (c >= 0 && g_hide) { [NSCursor unhide]; g_hide = 0; } return c; }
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
U(GetForegroundWindow, void *, void) { return [NSApp isActive] ? g_focus : 0; }
U(SetForegroundWindow, int, void *w) { [NSApp activateIgnoringOtherApps:YES]; return 1; }
U(GetDesktopWindow, void *, void) { return 0; }
U(GetSystemMetrics, int, int i) { NSSize s = [NSScreen mainScreen].frame.size; return i == 0 || i == 78 ? s.width : i == 1 || i == 79 ? s.height : i == 80 ? 1 : i == 19 ? 1 : i == 43 ? 3 : 0; }
U(MessageBoxA, int, void *w, const char *t, const char *c, uint32_t f) { fprintf(stderr, "w64: MessageBox [%s] %s\n", c ? c : "", t ? t : ""); return 1; }
U(MessageBoxW, int, void *w, const uint16_t *t, const uint16_t *c, uint32_t f) { char a[512], b[128]; fprintf(stderr, "w64: MessageBox [%s] %s\n", nrw(c, b, 128), nrw(t, a, 512)); return 1; }
U(RegisterRawInputDevices, int, const uint8_t *d, uint32_t n, uint32_t sz) { for (uint32_t i = 0; i < n; i++, d += sz) { uint16_t u = *(uint16_t *)(d + 2); uint32_t rm = *(uint32_t *)(d + 4) & 1; int b = u == 2 ? 1 : u == 6 ? 2 : 0; if (rm) g_raw &= ~b; else g_raw |= b; } return 1; }
U(GetRawInputData, uint32_t, uint64_t h, uint32_t cmd, uint8_t *o, uint32_t *n, uint32_t hs) { uint32_t i = (uint32_t)(h - 0x1000) & 255, k = g_rawq[i].kind, need = cmd == 0x10000005 ? 24 : k ? 40 : 48; if (!o) { *n = need; return 0; } if (*n < need) return ~0u; memset(o, 0, need); uint32_t hd[2] = {k ? 1 : 0, k ? 40 : 48}; memcpy(o, hd, 8); o[8] = 1; if (need == 24) return 24;
    if (k) { uint16_t v[4] = {g_rawq[i].scan & 0xff, (g_rawq[i].up ? 1 : 0) | (g_rawq[i].scan >> 8 ? 2 : 0), 0, g_rawq[i].vk}; memcpy(o + 24, v, 8); uint32_t m = g_rawq[i].up ? 0x101 : 0x100; memcpy(o + 32, &m, 4); } else { uint16_t f[2] = {g_rawq[i].btn, g_rawq[i].wheel}; memcpy(o + 28, f, 4); memcpy(o + 36, &g_rawq[i].dx, 4); memcpy(o + 40, &g_rawq[i].dy, 4); } return need; }
W64(XINPUT1_3, XInputGetState, uint32_t, uint32_t i, void *s) { return 1167; }
W64(XINPUT1_4, XInputGetState, uint32_t, uint32_t i, void *s) { return 1167; }
