/* Sound out, sockets, shell folders, random numbers and other small Windows services for 64-bit programs. */
#include "w64.h"
#import <Cocoa/Cocoa.h>
#import <AudioToolbox/AudioToolbox.h>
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
W64(gdi32, CreateDCW, void *, void *a, void *b, void *c, void *d) { return 0; }
W64(gdi32, DeleteDC, int, void *d) { return 1; }
W64(gdi32, DeleteObject, int, void *d) { return 1; }
W64(gdi32, GetDeviceCaps, int, void *d, int i) { return i == 88 || i == 90 ? 96 : i == 12 ? 32 : i == 14 ? 1 : i == 116 ? 60 : 0; }
W64(gdi32, CreateRectRgn, void *, int a, int b, int c, int d) { return (void *)1; }
W64(gdi32, CombineRgn, int, void *a, void *b, void *c, int m) { return 1; }
W64(gdi32, CreateSolidBrush, void *, uint32_t c) { return (void *)1; }
W64(gdi32, GetDeviceGammaRamp, int, void *d, void *r) { return 0; }
W64(gdi32, SetDeviceGammaRamp, int, void *d, void *r) { return 0; }
W64(gdi32, CreateCompatibleDC, void *, void *d) { return (void *)2; }
W64(gdi32, CreateCompatibleBitmap, void *, void *d, int w, int h) { return (void *)3; }
W64(gdi32, CreateBitmap, void *, int w, int h, uint32_t p, uint32_t b, void *d) { return (void *)3; }
W64(gdi32, CreateDIBSection, void *, void *d, const uint8_t *bi, uint32_t u, void **bits, void *s, uint32_t o) { int32_t w, h; memcpy(&w, bi + 4, 4); memcpy(&h, bi + 8, 4); *bits = calloc((size_t)(w < 0 ? -w : w) * (h < 0 ? -h : h) + 16, 4); return (void *)3; }
W64(gdi32, SelectObject, void *, void *d, void *o) { return (void *)3; }
W64(gdi32, GetDIBits, int, void *d, void *b, uint32_t s, uint32_t n, void *p, void *i, uint32_t u) { return 0; }
W64(gdi32, GetICMProfileW, int, void *d, uint32_t *n, void *o) { return 0; }
