/* Sound out, sockets, shell folders, random numbers and other small Windows services for 64-bit programs. */
#include "w64.h"
#import <Cocoa/Cocoa.h>
#import <AudioToolbox/AudioToolbox.h>
#import <QuartzCore/QuartzCore.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <errno.h>
#include <unistd.h>
#include <sys/stat.h>
const char *w64_cmdline(void); int w64_hpath(const char *, char *, int); int w64_wide(const uint16_t *, char *, int);
static void n2w(const char *s, uint16_t *o, int n) { int i = 0; for (; s[i] && i < n - 1; i++) o[i] = (uint8_t)s[i]; o[i] = 0; }
/* ---- waveOut on Core Audio */
typedef struct { AudioQueueRef q; uint64_t cb, inst; uint32_t mode; } wout;
static void wdone(void *u, AudioQueueRef q, AudioQueueBufferRef b) { wout *o = u; w64_thread_attach(); uint8_t *h = b->mUserData; AudioQueueFreeBuffer(q, b); uint32_t f; memcpy(&f, h + 24, 4); f = (f & ~0x10u) | 1; memcpy(h + 24, &f, 4);
    if (o->mode == 0x30000) ((WINAPI64 void (*)(void *, uint32_t, uint64_t, uint64_t, uint64_t))o->cb)(o, 0x3bd, o->inst, (uint64_t)h, 0); else if (o->mode == 0x50000) { void *w64_proc_or_missing(const char *, const char *); ((WINAPI64 int (*)(uint64_t))w64_proc_or_missing("KERNEL32.dll", "SetEvent"))(o->cb); } }
#define WM(n, r, ...) W64(winmm, n, r, __VA_ARGS__)
WM(waveOutOpen, uint32_t, wout **o, uint32_t dev, const uint16_t *f, uint64_t cb, uint64_t inst, uint32_t fl) {
    uint32_t tag = f[0], ch = f[1], rate = *(uint32_t *)(f + 2), al = f[6], bits = f[7]; if (tag == 0xfffe) tag = f[12]; if (tag != 1 && tag != 3) return 32; AudioStreamBasicDescription d = {rate, kAudioFormatLinearPCM, (tag == 3 ? kAudioFormatFlagIsFloat : bits > 8 ? kAudioFormatFlagIsSignedInteger : 0) | kAudioFormatFlagIsPacked, al, 1, al, ch, bits, 0}; if (fl & 1) return 0;
    wout *w = calloc(1, sizeof *w); w->cb = cb; w->inst = inst; w->mode = fl & 0x70000; if (AudioQueueNewOutput(&d, wdone, w, NULL, NULL, 0, &w->q)) { free(w); return 32; } AudioQueueStart(w->q, NULL); *o = w; fprintf(stderr, "winmm: sound out %u Hz, %u channels, %u bits\n", rate, ch, bits); if (w->mode == 0x30000) ((WINAPI64 void (*)(void *, uint32_t, uint64_t, uint64_t, uint64_t))cb)(w, 0x3bb, inst, 0, 0); return 0; }
WM(waveOutPrepareHeader, uint32_t, void *o, uint8_t *h, uint32_t n) { h[24] |= 2; return 0; }
WM(waveOutUnprepareHeader, uint32_t, void *o, uint8_t *h, uint32_t n) { if (h[24] & 0x10) return 33; h[24] &= ~2; return 0; }
static uint64_t g_sound; static int g_loud;
WM(waveOutWrite, uint32_t, wout *o, uint8_t *h, uint32_t n) { void *p = *(void **)h; uint32_t len; memcpy(&len, h + 8, 4); AudioQueueBufferRef b; if (AudioQueueAllocateBuffer(o->q, len, &b)) return 7; memcpy(b->mAudioData, p, len); b->mAudioDataByteSize = len; b->mUserData = h; h[24] = (h[24] | 0x10) & ~1; g_sound += len; if (!g_loud) for (uint32_t i = 0; i < len; i++) if (((uint8_t *)p)[i]) { g_loud = 1; fprintf(stderr, "winmm: first audible sample after %llu bytes\n", g_sound); break; } return AudioQueueEnqueueBuffer(o->q, b, 0, NULL) ? 1 : 0; }
WM(waveOutReset, uint32_t, wout *o) { AudioQueueReset(o->q); return 0; }
WM(waveOutClose, uint32_t, wout *o) { AudioQueueDispose(o->q, true); free(o); return 0; }
WM(waveOutGetNumDevs, uint32_t, void) { return 1; }
WM(waveOutGetDevCapsW, uint32_t, uint64_t d, uint8_t *o, uint32_t n) { uint8_t c[132] = {0}; n2w("Mac sound", (uint16_t *)(c + 8), 32); uint32_t f = 0xfffff; memcpy(c + 72, &f, 4); c[76] = 2; memcpy(o, c, n < 132 ? n : 132); return 0; }
WM(waveOutGetErrorTextW, uint32_t, uint32_t e, uint16_t *o, uint32_t n) { n2w("sound error", o, n); return 0; }
WM(waveInGetNumDevs, uint32_t, void) { return 0; }
WM(timeBeginPeriod, uint32_t, uint32_t p) { return 0; }
WM(timeEndPeriod, uint32_t, uint32_t p) { return 0; }
WM(timeGetTime, uint32_t, void) { return (uint32_t)(clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1000000); }
/* ---- sockets: start-up and byte order only; there is no network yet, and calls say so */
#define WS(n, r, ...) W64(wsock32, n, r, __VA_ARGS__) W64ALIAS(wsock32, ws2_32, n)
static __thread int g_wse;
static uint32_t wsstart(uint16_t v, uint8_t *d) { memset(d, 0, 408); memcpy(d, &v, 2); memcpy(d + 2, &v, 2); return 0; }
W64(wsock32, WSAStartup, uint32_t, uint16_t v, uint8_t *d) { return wsstart(v, d); }
W64(wsock32, WSACleanup, int, void) { return 0; }
W64(wsock32, WSAGetLastError, int, void) { return g_wse; }
W64(wsock32, WSASetLastError, void, int e) { g_wse = e; }
W64(wsock32, socket, uint64_t, int a, int b, int c) { g_wse = 10050; return ~0ull; }
W64(ws2_32, WSASocketW, uint64_t, int a, int b, int c, void *i, uint32_t g, uint32_t f) { g_wse = 10050; return ~0ull; }
W64(wsock32, closesocket, int, uint64_t s) { return 0; }
W64(wsock32, htons, uint16_t, uint16_t v) { return __builtin_bswap16(v); }
W64(wsock32, ntohs, uint16_t, uint16_t v) { return __builtin_bswap16(v); }
W64(wsock32, htonl, uint32_t, uint32_t v) { return __builtin_bswap32(v); }
W64(wsock32, ntohl, uint32_t, uint32_t v) { return __builtin_bswap32(v); }
W64(ws2_32, getaddrinfo, int, void *a, void *b, void *c, void **o) { *o = 0; return 11001; }
W64(ws2_32, freeaddrinfo, void, void *a) {}
/* ---- random numbers, shell, COM not present, version, registry */
W64(advapi32, SystemFunction036, uint8_t, void *p, uint32_t n) { arc4random_buf(p, n); return 1; }
W64(advapi32, CryptAcquireContextA, int, void **h, void *a, void *b, uint32_t t, uint32_t f) { *h = (void *)1; return 1; }
W64(advapi32, CryptGenRandom, int, void *h, uint32_t n, void *p) { arc4random_buf(p, n); return 1; }
W64(advapi32, CryptReleaseContext, int, void *h, uint32_t f) { return 1; }
W64(advapi32, RegQueryValueExA, int, void *k, void *n, void *r, void *t, void *d, void *s) { return 2; }
W64(advapi32, RegQueryValueExW, int, void *k, void *n, void *r, void *t, void *d, void *s) { return 2; }
W64(bcrypt, BCryptGenRandom, uint32_t, void *h, void *p, uint32_t n, uint32_t f) { arc4random_buf(p, n); return 0; }
static void appdata(void) { char p[1024]; if (w64_hpath("C:\\daisy\\AppData", p, 1024)) mkdir(p, 0755); }
W64(shell32, SHGetFolderPathA, uint32_t, void *w, int id, void *t, uint32_t f, char *o) { appdata(); strcpy(o, "C:\\daisy\\AppData"); return 0; }
W64(shell32, SHGetFolderPathW, uint32_t, void *w, int id, void *t, uint32_t f, uint16_t *o) { appdata(); n2w("C:\\daisy\\AppData", o, 260); return 0; }
W64(shell32, CommandLineToArgvW, uint16_t **, const uint16_t *c, int *n) { uint16_t **v = calloc(66, 8); int k = 0; while (*c && k < 64) { while (*c == ' ') c++; if (!*c) break; int q = 0; uint16_t *o = malloc(2 * 1024), *p = o; while (*c && (q || *c != ' ') && p - o < 1023) { if (*c == '"') q = !q; else *p++ = *c; c++; } *p = 0; v[k++] = o; } *n = k; return v; }
W64(shell32, DragAcceptFiles, void, void *w, int a) {}
W64(shlwapi, PathFileExistsW, int, const uint16_t *w) { char b[1024], p[1024]; int ok = w64_wide(w, b, 1024) && w64_hpath(b, p, 1024) && !access(p, F_OK); if (!ok) *(uint32_t *)(w64_teb() + 0x68) = 2; return ok; }
W64(shlwapi, PathIsDirectoryA, int, const char *w) { char p[1024]; struct stat s; return w64_hpath(w, p, 1024) && !stat(p, &s) && S_ISDIR(s.st_mode) ? 0x10 : 0; }
W64(ole32, CoInitializeEx, uint32_t, void *r, uint32_t f) { return 0; }
W64(ole32, CoUninitialize, void, void) {}
W64(ole32, CoCreateInstance, uint32_t, void *c, void *o, uint32_t x, void *i, void **p) { *p = 0; return 0x80040154u; }
W64(ole32, CoTaskMemFree, void, void *p) { free(p); }
W64(ole32, PropVariantClear, uint32_t, void *p) { return 0; }
W64(ole32, CLSIDFromString, uint32_t, void *s, uint8_t *g) { memset(g, 0, 16); return 0x800401f3u; }
W64(version, GetFileVersionInfoSizeA, uint32_t, void *n, void *h) { return 0; }
W64(setupapi, SetupDiGetClassDevsA, void *, void *g, void *e, void *w, uint32_t f) { return (void *)-1; }
W64(setupapi, SetupDiDestroyDeviceInfoList, int, void *h) { return 1; }
W64(setupapi, SetupDiEnumDeviceInterfaces, int, void *a, void *b, void *c, uint32_t i, void *d) { return 0; }
W64(setupapi, SetupDiEnumDeviceInfo, int, void *a, uint32_t i, void *d) { return 0; }
W64(discord_game_sdk, DiscordCreate, int, int v, void *p, void **o) { *o = 0; return 4; }
#define IM(n, r, ...) W64(imm32, n, r, __VA_ARGS__)
IM(ImmGetContext, void *, void *w) { return 0; }
IM(ImmReleaseContext, int, void *w, void *c) { return 1; }
IM(ImmAssociateContext, void *, void *w, void *c) { return 0; }
IM(ImmGetIMEFileNameA, uint32_t, void *k, char *o, uint32_t n) { if (n) *o = 0; return 0; }
W64(gdi32, CreateRectRgn, void *, int a, int b, int c, int d) { return (void *)1; }
W64(gdi32, CombineRgn, int, void *a, void *b, void *c, int m) { return 1; }
W64(gdi32, GetDeviceGammaRamp, int, void *d, void *r) { return 0; }
W64(gdi32, SetDeviceGammaRamp, int, void *d, void *r) { return 0; }
W64(gdi32, GetICMProfileW, int, void *d, uint32_t *n, void *o) { return 0; }

static uint32_t c_nosec(void) { return 0x80090302u; }
static WINAPI64 uint32_t secfail(void) { return 0x80090305u; }
W64(Secur32, InitSecurityInterfaceA, void *, void) { static void *t[40]; if (!t[0]) { t[0] = (void *)1; for (int i = 1; i < 40; i++) t[i] = (void *)secfail; } return t; }
W64(Secur32, InitSecurityInterfaceW, void *, void) { return w_Secur32_InitSecurityInterfaceA(); }
W64(shlwapi, PathIsRelativeA, int, const char *p) { return !(p[0] && p[1] == ':') && p[0] != '\\'; }
W64(shlwapi, PathIsRelativeW, int, const uint16_t *p) { return !(p[0] && p[1] == ':') && p[0] != '\\'; }
W64(shlwapi, PathIsUNCW, int, const uint16_t *p) { return p[0] == '\\' && p[1] == '\\'; }
W64(shell32, SHGetKnownFolderPath, uint32_t, void *g, uint32_t f, void *t, uint16_t **o) { appdata(); *o = malloc(64); n2w("C:\\daisy\\AppData", *o, 32); return 0; }
W64(shell32, ExtractIconExW, uint32_t, void *f, int i, void *l, void *s, uint32_t n) { return 0; }
W64(shell32, ExtractIconW, void *, void *h, void *f, uint32_t i) { return 0; }
W64(shell32, ShellExecuteW, int64_t, void *w, void *o, void *f, void *p, void *d, int s) { return 2; }
W64(shell32, Shell_NotifyIconW, int, uint32_t m, void *d) { return 1; }
W64(ole32, CoInitialize, uint32_t, void *r) { return 0; }
W64(ole32, OleInitialize, uint32_t, void *r) { return 0; }
W64(ole32, OleUninitialize, void, void) {}
W64(ole32, RegisterDragDrop, uint32_t, void *w, void *t) { return 0; }
W64(ole32, RevokeDragDrop, uint32_t, void *w) { return 0; }
W64(advapi32, GetUserNameA, int, char *o, uint32_t *n) { strcpy(o, "Player"); *n = 7; return 1; }
W64(advapi32, GetUserNameW, int, uint16_t *o, uint32_t *n) { n2w("Player", o, 7); *n = 7; return 1; }
W64(advapi32, OpenProcessToken, int, void *p, uint32_t a, void **t) { *t = (void *)1; return 1; }
W64(advapi32, RegCreateKeyExW, int, void *k, void *n, uint32_t r, void *c, uint32_t o, uint32_t s, void *a, void **h, void *d) { return 5; }
W64(dbghelp, SymInitializeW, int, void *p, void *s, int i) { return 0; }
W64(dbghelp, SymSetOptions, uint32_t, uint32_t o) { return o; }
W64(wsock32, gethostname, int, char *o, int n) { snprintf(o, n, "mac"); return 0; }
W64(wsock32, inet_addr, uint32_t, const char *s) { return 0xffffffff; }
W64(winmm, timeGetDevCaps, uint32_t, uint32_t *o, uint32_t n) { o[0] = 1; o[1] = 1000000; return 0; }
W64(winmm, midiOutGetNumDevs, uint32_t, void) { return 0; }
W64(iphlpapi, GetAdaptersAddresses, uint32_t, uint32_t f, uint32_t g, void *r, void *a, uint32_t *n) { return 232; }
/* ---- GDI: memory bitmaps, and copying them to a window, the way older programs draw */
typedef struct { int kind, w, h, bpp, stride, own; uint8_t *bits; uint32_t pal[256], color; } gobj;   /* 1 bitmap 2 brush 3 other */
typedef struct { int kind; void *win; gobj *bmp, *br; uint32_t text, bk; } gdc;   /* kind 9 */
NSView *w64_view(void *);
static gobj *g_one(int k) { gobj *o = calloc(1, sizeof *o); o->kind = k; return o; }
W64(user32, GetDC, void *, void *w) { gdc *d = calloc(1, sizeof *d); d->kind = 9; d->win = w; return d; }
W64(user32, GetWindowDC, void *, void *w) { return w_user32_GetDC(w); }
W64(user32, ReleaseDC, int, void *w, gdc *d) { free(d); return 1; }
W64(user32, BeginPaint, void *, void *w, uint8_t *ps) { memset(ps, 0, 72); void *d = w_user32_GetDC(w); memcpy(ps, &d, 8); NSSize s = w64_view(w).bounds.size; int32_t r[4] = {0, 0, (int)s.width, (int)s.height}; memcpy(ps + 12, r, 16); return d; }
W64(user32, EndPaint, int, void *w, uint8_t *ps) { void *d; memcpy(&d, ps, 8); free(d); return 1; }
W64(gdi32, CreateDCW, void *, void *a, void *b, void *c, void *d) { return 0; }
W64(gdi32, CreateCompatibleDC, void *, void *x) { gdc *d = calloc(1, sizeof *d); d->kind = 9; return d; }
W64(gdi32, DeleteDC, int, gdc *d) { free(d); return 1; }
W64(gdi32, DeleteObject, int, gobj *o) { if (!o || (uint64_t)o < 0x10000) return 1; if (o->kind == 1 && o->own) free(o->bits); if (o->kind >= 1 && o->kind <= 3) { o->kind = 0; free(o); } return 1; }
W64(gdi32, GetDeviceCaps, int, void *d, int i) { return i == 88 || i == 90 ? 96 : i == 12 ? 32 : i == 14 ? 1 : i == 116 ? 60 : i == 8 ? (int)[NSScreen mainScreen].frame.size.width : i == 10 ? (int)[NSScreen mainScreen].frame.size.height : 0; }
static gobj *bmp(int w, int h, int bpp) { gobj *o = g_one(1); o->w = w; o->h = h; o->bpp = bpp; o->stride = ((abs(w) * bpp + 31) / 32) * 4; o->bits = calloc((size_t)o->stride * abs(h) + 16, 1); o->own = 1; return o; }
W64(gdi32, CreateCompatibleBitmap, void *, void *d, int w, int h) { return bmp(w, -h, 32); }
W64(gdi32, CreateBitmap, void *, int w, int h, uint32_t p, uint32_t b, const void *d) { return bmp(w, -h, b ? b : 32); }
W64(gdi32, CreateDIBSection, void *, void *d, const uint8_t *bi, uint32_t u, void **bits, void *s, uint32_t o) { int32_t w, h; uint16_t bp; memcpy(&w, bi + 4, 4); memcpy(&h, bi + 8, 4); memcpy(&bp, bi + 14, 2); gobj *b = bmp(w, h, bp); if (bp <= 8) memcpy(b->pal, bi + 40, 4u << bp); if (bits) *bits = b->bits; return b; }
W64(gdi32, SelectObject, void *, gdc *d, gobj *o) { if (!d || !o || (uint64_t)o < 0x10000) return (void *)1; if (o->kind == 1) { gobj *p = d->bmp; d->bmp = o; return p ? (void *)p : (void *)g_one(3); } if (o->kind == 2) { gobj *p = d->br; d->br = o; return p ? (void *)p : (void *)g_one(3); } return g_one(3); }
W64(gdi32, SetDIBColorTable, uint32_t, gdc *d, uint32_t s, uint32_t n, const uint32_t *c) { if (d->bmp) for (uint32_t i = 0; i < n && s + i < 256; i++) d->bmp->pal[s + i] = c[i]; return n; }
W64(gdi32, CreateSolidBrush, void *, uint32_t c) { gobj *o = g_one(2); o->color = c; return o; }
W64(gdi32, CreatePen, void *, int s, int w, uint32_t c) { return g_one(3); }
W64(gdi32, GetStockObject, void *, int i) { gobj *o = g_one(2); o->color = i == 4 ? 0 : 0xffffff; return o; }
W64(gdi32, CreateFontW, void *, int a, int b, int c, int d, int e, uint32_t f, uint32_t g, uint32_t h, uint32_t i, uint32_t j, uint32_t k, uint32_t l, uint32_t m, void *n) { return g_one(3); }
W64(gdi32, CreateFontIndirectW, void *, void *f) { return g_one(3); }
W64(gdi32, AddFontResourceExW, int, void *n, uint32_t f, void *r) { return 0; }
W64(gdi32, SetBkMode, int, gdc *d, int m) { return 1; }
W64(gdi32, SetTextColor, uint32_t, gdc *d, uint32_t c) { return 0; }
W64(gdi32, GetTextExtentPoint32A, int, void *d, const char *s, int n, int32_t *o) { o[0] = n * 7; o[1] = 14; return 1; }
W64(gdi32, GetTextExtentPoint32W, int, void *d, const uint16_t *s, int n, int32_t *o) { o[0] = n * 7; o[1] = 14; return 1; }
W64(gdi32, GetTextMetricsW, int, void *d, int32_t *o) { memset(o, 0, 60); o[0] = 14; o[1] = 11; o[2] = 3; o[5] = 7; o[6] = 12; return 1; }
W64(gdi32, GdiFlush, int, void) { return 1; }
W64(gdi32, GetDIBits, int, void *d, gobj *b, uint32_t s, uint32_t n, void *p, uint8_t *bi, uint32_t u) { if (!p) { uint16_t bp = 32; memcpy(bi + 14, &bp, 2); return 1; } if (!b || b->kind != 1) return 0; memcpy(p, b->bits, (size_t)b->stride * (n < (uint32_t)abs(b->h) ? n : (uint32_t)abs(b->h))); return n; }
static uint32_t pix(const gobj *b, int x, int y) { if (x < 0 || y < 0 || x >= b->w || y >= abs(b->h)) return 0; const uint8_t *r = b->bits + (size_t)b->stride * (b->h > 0 ? b->h - 1 - y : y); switch (b->bpp) { case 8: return b->pal[r[x]] & 0xffffff; case 16: { uint16_t v = ((uint16_t *)r)[x]; return (v >> 10 & 31) << 19 | (v >> 5 & 31) << 11 | (v & 31) << 3; } case 24: return r[3*x] | r[3*x+1] << 8 | r[3*x+2] << 16; case 32: return ((uint32_t *)r)[x] & 0xffffff; case 1: return r[x >> 3] >> (7 - (x & 7)) & 1 ? 0xffffff : 0; } return 0; }
/* a window keeps its own picture; it is shown as the layer's contents */
static struct { void *w; uint32_t *px; int W, H; uint64_t n, t0; } g_srf[8];
static void show(int i) { CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB(); CGContextRef c = CGBitmapContextCreate(g_srf[i].px, g_srf[i].W, g_srf[i].H, 8, g_srf[i].W * 4, cs, kCGImageAlphaNoneSkipFirst | kCGBitmapByteOrder32Little); CGImageRef im = CGBitmapContextCreateImage(c); NSView *v = w64_view(g_srf[i].w); if (pthread_main_np()) { [CATransaction begin]; [CATransaction setDisableActions:YES]; v.layer.contents = (id)im; [CATransaction commit]; [CATransaction flush]; CGImageRelease(im); } else dispatch_async(dispatch_get_main_queue(), ^{ v.layer.contents = (id)im; CGImageRelease(im); }); CGContextRelease(c); CGColorSpaceRelease(cs);
    uint64_t n = ++g_srf[i].n; if (n == 60) fprintf(stderr, "gdi: 60 frames presented\n"); if (n % 600 == 1) { uint64_t t = clock_gettime_nsec_np(CLOCK_UPTIME_RAW); if (n > 1) fprintf(stderr, "gdi: %.1f fps (600 frames)\n", 600e9 / (t - g_srf[i].t0)); g_srf[i].t0 = t; } const char *sd = getenv("W64_SHOT"); if (sd && n % 60 == 0) { FILE *f = fopen(sd, "wb"); if (f) { fwrite(g_srf[i].px, 4, (size_t)g_srf[i].W * g_srf[i].H, f); fclose(f); } char p[1100]; snprintf(p, 1100, "%s.size", sd); if ((f = fopen(p, "w"))) { fprintf(f, "%d %d\n", g_srf[i].W, g_srf[i].H); fclose(f); } } }
static int srf(void *w) { NSSize s = w64_view(w).bounds.size; int W = s.width, H = s.height, f = -1; for (int i = 0; i < 8; i++) { if (g_srf[i].w == w) { f = i; break; } if (!g_srf[i].w && f < 0) f = i; } if (f < 0 || W < 1 || H < 1) return -1; if (g_srf[f].w != w || g_srf[f].W != W || g_srf[f].H != H) { free(g_srf[f].px); g_srf[f].px = calloc((size_t)W * H, 4); g_srf[f].w = w; g_srf[f].W = W; g_srf[f].H = H; } return f; }
static int stretch(gdc *d, int x, int y, int w, int h, const gobj *b, int sx, int sy, int sw, int sh) { if (!d || !b || w <= 0 || h <= 0 || sw <= 0 || sh <= 0) return 0; if (d->win) { int i = srf(d->win); if (i < 0) return 0; for (int v = 0; v < h; v++) { int Y = y + v; if (Y < 0 || Y >= g_srf[i].H) continue; for (int u = 0; u < w; u++) { int X = x + u; if (X >= 0 && X < g_srf[i].W) g_srf[i].px[(size_t)Y * g_srf[i].W + X] = pix(b, sx + (int)((int64_t)u * sw / w), sy + (int)((int64_t)v * sh / h)); } } show(i); return 1; }
    gobj *t = d->bmp; if (!t || t->bpp != 32) return 0; for (int v = 0; v < h; v++) for (int u = 0; u < w; u++) { int X = x + u, Y = y + v; if (X < 0 || Y < 0 || X >= t->w || Y >= abs(t->h)) continue; ((uint32_t *)(t->bits + (size_t)t->stride * (t->h > 0 ? t->h - 1 - Y : Y)))[X] = pix(b, sx + (int)((int64_t)u * sw / w), sy + (int)((int64_t)v * sh / h)); } return 1; }
W64(gdi32, BitBlt, int, gdc *d, int x, int y, int w, int h, gdc *s, int sx, int sy, uint32_t op) { return s ? stretch(d, x, y, w, h, s->bmp, sx, sy, w, h) : 1; }
W64(gdi32, StretchBlt, int, gdc *d, int x, int y, int w, int h, gdc *s, int sx, int sy, int sw, int sh, uint32_t op) { return stretch(d, x, y, w, h, s->bmp, sx, sy, sw, sh); }
static gobj dib(const void *p, const uint8_t *bi) { gobj b = {1}; uint16_t bp; memcpy(&b.w, bi + 4, 4); memcpy(&b.h, bi + 8, 4); memcpy(&bp, bi + 14, 2); b.bpp = bp; b.stride = ((b.w * bp + 31) / 32) * 4; b.bits = (uint8_t *)p; if (bp <= 8) memcpy(b.pal, bi + 40, 4u << bp); return b; }
W64(gdi32, StretchDIBits, int, gdc *d, int x, int y, int w, int h, int sx, int sy, int sw, int sh, const void *p, const uint8_t *bi, uint32_t u, uint32_t op) { gobj b = dib(p, bi); return stretch(d, x, y, w, h, &b, sx, sy, sw, sh) ? sh : 0; }
W64(gdi32, SetDIBitsToDevice, int, gdc *d, int x, int y, uint32_t w, uint32_t h, int sx, int sy, uint32_t s, uint32_t n, const void *p, const uint8_t *bi, uint32_t u) { gobj b = dib(p, bi); return stretch(d, x, y, w, h, &b, sx, sy, w, h) ? h : 0; }
W64(user32, FillRect, int, gdc *d, const int32_t *r, gobj *b) { if (!d || !d->win) return 1; int i = srf(d->win); uint32_t c = b && (uint64_t)b > 0x10000 && b->kind == 2 ? (b->color & 255) << 16 | (b->color & 0xff00) | b->color >> 16 & 255 : 0; if (i >= 0) { for (int y = r[1] < 0 ? 0 : r[1]; y < r[3] && y < g_srf[i].H; y++) for (int x = r[0] < 0 ? 0 : r[0]; x < r[2] && x < g_srf[i].W; x++) g_srf[i].px[(size_t)y * g_srf[i].W + x] = c; show(i); } return 1; }
W64(gdi32, ChoosePixelFormat, int, void *d, void *f) { return 0; }
W64(gdi32, SwapBuffers, int, void *d) { return 0; }
