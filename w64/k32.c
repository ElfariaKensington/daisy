#include "w64.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <time.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/sysctl.h>
#include <mach/mach_time.h>
extern const w64_mod *w64_main;
void *w64_module(const char *), *w64_proc(void *, const char *);
#define K(nm, ret, ...) W64(KERNEL32, nm, ret, __VA_ARGS__)
static void err(uint32_t e) { *(uint32_t *)(w64_teb() + 0x68) = e; }
/* handles: 0x100+fd = file; pointers below are objects */
typedef struct { int kind; pthread_t t; int done; uint32_t code; pthread_mutex_t m; pthread_cond_t c; void *f, *arg; int fd; uint64_t size; } obj;
static void *trun(void *p) { obj *o = p; w64_thread_attach(); uint32_t r = ((WINAPI64 uint32_t (*)(void *))o->f)(o->arg); pthread_mutex_lock(&o->m); o->done = 1; o->code = r; pthread_cond_broadcast(&o->c); pthread_mutex_unlock(&o->m); return 0; }
uint64_t w64_thread(void *f, void *arg, uint32_t *id, uint64_t stk) {
    obj *o = calloc(1, sizeof *o); o->kind = 1; o->f = f; o->arg = arg; pthread_mutex_init(&o->m, 0); pthread_cond_init(&o->c, 0);
    pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setstacksize(&a, stk < (1 << 20) ? 1 << 20 : (stk + 0xffff) & ~0xffffull); pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&o->t, &a, trun, o)) { free(o); return 0; }
    uint64_t t; pthread_threadid_np(o->t, &t); if (id) *id = (uint32_t)t; return (uint64_t)o; }
K(CreateThread, uint64_t, void *sa, uint64_t stk, void *f, void *arg, uint32_t fl, uint32_t *id) { return w64_thread(f, arg, id, stk); }
K(WaitForSingleObject, uint32_t, obj *o, uint32_t ms) {
    if (!o || o->kind != 1) { fprintf(stderr, "w64: wait on an unknown handle\n"); return 0xffffffff; }
    uint32_t r = 0; pthread_mutex_lock(&o->m);
    if (ms == 0xffffffff) while (!o->done) pthread_cond_wait(&o->c, &o->m);
    else { struct timespec ts = {ms / 1000, ms % 1000 * 1000000}; while (!o->done) if (pthread_cond_timedwait_relative_np(&o->c, &o->m, &ts)) { r = 258; break; } }
    pthread_mutex_unlock(&o->m); return r; }
K(CloseHandle, int, uint64_t h) { if (h >= 0x100 && h < 0x10000) return !close((int)h - 0x100); return 1; }
/* condition variables live in the program's 8-byte slot as a pointer */
static pthread_cond_t *cvp(void **v) { static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER; if (!__atomic_load_n(v, __ATOMIC_ACQUIRE)) { pthread_mutex_lock(&m); if (!*v) { pthread_cond_t *c = malloc(sizeof *c); pthread_cond_init(c, 0); __atomic_store_n(v, c, __ATOMIC_RELEASE); } pthread_mutex_unlock(&m); } return *v; }
K(InitializeConditionVariable, void, void **v) { *v = 0; }
K(WakeConditionVariable, void, void **v) { pthread_cond_signal(cvp(v)); }
K(WakeAllConditionVariable, void, void **v) { pthread_cond_broadcast(cvp(v)); }
K(SleepConditionVariableCS, int, void **v, pthread_mutex_t **cs, uint32_t ms) {
    if (ms == 0xffffffff) return !pthread_cond_wait(cvp(v), *cs);
    struct timespec ts = {ms / 1000, ms % 1000 * 1000000}; if (pthread_cond_timedwait_relative_np(cvp(v), *cs, &ts)) { err(1460); return 0; } return 1; }
K(InitializeCriticalSectionAndSpinCount, int, pthread_mutex_t **c, uint32_t n) { pthread_mutexattr_t a; pthread_mutexattr_init(&a); pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE); *c = malloc(sizeof **c); pthread_mutex_init(*c, &a); return 1; }
static uint64_t g_tlsmask;
K(TlsAlloc, uint32_t, void) { for (uint32_t i = 0; i < 64; i++) { uint64_t b = 1ull << i; if (!(__atomic_fetch_or(&g_tlsmask, b, __ATOMIC_SEQ_CST) & b)) return i; } return 0xffffffff; }
K(TlsFree, int, uint32_t i) { __atomic_fetch_and(&g_tlsmask, ~(1ull << i), __ATOMIC_SEQ_CST); return 1; }
K(TlsGetValue, uint64_t, uint32_t i) { err(0); return i < 64 ? ((uint64_t *)(w64_teb() + 0x1480))[i] : 0; }
K(TlsSetValue, int, uint32_t i, uint64_t v) { if (i >= 64) return 0; ((uint64_t *)(w64_teb() + 0x1480))[i] = v; return 1; }
K(SetLastError, void, uint32_t e) { err(e); }
K(EncodePointer, void *, void *p) { return p; }
K(DecodePointer, void *, void *p) { return p; }
K(GetCurrentProcessId, uint32_t, void) { return getpid(); }
K(GetCurrentThreadId, uint32_t, void) { return *(uint32_t *)(w64_teb() + 0x48); }
K(GetSystemTimeAsFileTime, void, uint64_t *t) { struct timeval v; gettimeofday(&v, 0); *t = (v.tv_sec * 1000000ull + v.tv_usec) * 10 + 116444736000000000ull; }
K(QueryPerformanceCounter, int, int64_t *v) { *v = clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 100; return 1; }
K(QueryPerformanceFrequency, int, int64_t *v) { *v = 10000000; return 1; }
K(GetTickCount, uint32_t, void) { return (uint32_t)(clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1000000); }
K(GetTickCount64, uint64_t, void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1000000; }
K(TerminateProcess, int, void *p, uint32_t c) { fflush(0); _exit(c); }
/* lock-free list: one lock is enough for correctness */
static pthread_mutex_t g_sl = PTHREAD_MUTEX_INITIALIZER;
K(InterlockedPushEntrySList, void *, void **h, void **e) { pthread_mutex_lock(&g_sl); void *o = h[1]; *e = o; h[1] = e; pthread_mutex_unlock(&g_sl); return o; }
K(InterlockedFlushSList, void *, void **h) { pthread_mutex_lock(&g_sl); void *o = h[1]; h[1] = 0; pthread_mutex_unlock(&g_sl); return o; }
K(InitializeSListHead, void, void **h) { h[0] = h[1] = 0; }
static void nar(const uint16_t *w, char *b, int n) { int i = 0; for (; w[i] && i < n - 1; i++) b[i] = (char)w[i]; b[i] = 0; }
K(GetModuleHandleW, void *, const uint16_t *n) { if (!n) return (void *)(w64_main ? w64_main->base : 0); char b[128]; nar(n, b, 128); return w64_module(b); }
K(LoadLibraryExW, void *, const uint16_t *n, void *f, uint32_t fl) { char b[128]; nar(n, b, 128); void *h = w64_module(b); if (!h) err(126); return h; }
K(LoadLibraryExA, void *, const char *n, void *f, uint32_t fl) { void *h = w64_module(n); if (!h) err(126); return h; }
K(FreeLibrary, int, void *h) { return 1; }
K(GetModuleFileNameA, uint32_t, void *h, char *b, uint32_t n) { return snprintf(b, n, "C:\\daisy\\%s", w64_main ? w64_main->name : "app.exe"); }
K(GetModuleFileNameW, uint32_t, void *h, uint16_t *b, uint32_t n) { char s[256]; int k = snprintf(s, 256, "C:\\daisy\\%s", w64_main ? w64_main->name : "app.exe"); for (int i = 0; i <= k && i < (int)n; i++) b[i] = s[i]; return k; }
K(GetSystemInfo, void, uint32_t *s) { memset(s, 0, 48); s[0] = 9; s[1] = 4096; ((uint64_t *)s)[1] = 0x10000; ((uint64_t *)s)[2] = 0x7ffffffeffffull; int n = 1; size_t z = 4; sysctlbyname("hw.logicalcpu", &n, &z, 0, 0); ((uint64_t *)s)[3] = n >= 64 ? ~0ull : (1ull << n) - 1; s[8] = n; s[9] = 8664; s[10] = 0x10000; ((uint16_t *)s)[22] = 6; }
K(GlobalMemoryStatusEx, int, uint32_t *s) { uint64_t m = 0; size_t z = 8; sysctlbyname("hw.memsize", &m, &z, 0, 0); uint64_t *q = (uint64_t *)s; s[1] = 50; q[1] = m; q[2] = m / 2; q[3] = m * 2; q[4] = m; q[5] = 0x7ffffffe0000ull; q[6] = q[5] / 2; return 1; }
K(GetCPInfo, int, uint32_t cp, uint32_t *i) { memset(i, 0, 20); i[0] = 1; ((uint8_t *)i)[4] = '?'; return 1; }
K(GetConsoleMode, int, void *h, uint32_t *m) { err(6); return 0; }
K(GetFileType, uint32_t, uint64_t h) { struct stat s; if (h < 0x100 || fstat((int)h - 0x100, &s)) return 0; return S_ISREG(s.st_mode) ? 1 : S_ISCHR(s.st_mode) ? 2 : 3; }
K(GetFileInformationByHandle, int, uint64_t h, uint8_t *o) { struct stat s; if (h < 0x100 || h > 0xffff || fstat((int)h - 0x100, &s)) { err(6); return 0; } memset(o, 0, 52); uint32_t v = 0x80; memcpy(o, &v, 4); v = (uint32_t)(s.st_size >> 32); memcpy(o + 32, &v, 4); v = (uint32_t)s.st_size; memcpy(o + 36, &v, 4); v = 1; memcpy(o + 40, &v, 4); v = (uint32_t)s.st_ino; memcpy(o + 48, &v, 4); v = s.st_dev; memcpy(o + 28, &v, 4); return 1; }
K(GetFileInformationByHandleEx, int, uint64_t h, int c, void *o, uint32_t n) { err(50); return 0; }
K(SetConsoleCtrlHandler, int, void *f, int a) { return 1; }
K(SetPriorityClass, int, void *p, uint32_t c) { return 1; }
K(FormatMessageA, uint32_t, uint32_t f, void *s, uint32_t e, uint32_t l, char *b, uint32_t n, void *a) { return f & 0x100 ? 0 : snprintf(b, n, "Windows error %u", e); }
K(GetTempPathA, uint32_t, uint32_t n, char *b) { return snprintf(b, n, "/tmp/"); }
K(MultiByteToWideChar, int, uint32_t cp, uint32_t fl, const uint8_t *s, int n, uint16_t *o, int cap) {
    int k = 0; if (n < 0) n = (int)strlen((char *)s) + 1;
    for (int i = 0; i < n;) { uint32_t c = s[i++]; int x = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : 0; if (x) { c &= 0x3f >> x; while (x-- && i < n) c = c << 6 | (s[i++] & 63); }
        int u = c > 0xffff ? 2 : 1; if (cap) { if (k + u > cap) { err(122); return 0; } if (u == 2) { o[k] = 0xd800 + ((c - 0x10000) >> 10); o[k + 1] = 0xdc00 + ((c - 0x10000) & 0x3ff); } else o[k] = c; } k += u; }
    return k; }
K(WideCharToMultiByte, int, uint32_t cp, uint32_t fl, const uint16_t *s, int n, uint8_t *o, int cap, void *d, int *used) {
    int k = 0; if (n < 0) { n = 0; while (s[n]) n++; n++; }
    for (int i = 0; i < n; i++) { uint32_t c = s[i]; if (c >= 0xd800 && c < 0xdc00 && i + 1 < n) c = 0x10000 + ((c - 0xd800) << 10) + (s[++i] - 0xdc00); uint8_t b[4]; int u;
        if (c < 0x80) { b[0] = c; u = 1; } else if (c < 0x800) { b[0] = 0xc0 | c >> 6; b[1] = 0x80 | (c & 63); u = 2; } else if (c < 0x10000) { b[0] = 0xe0 | c >> 12; b[1] = 0x80 | (c >> 6 & 63); b[2] = 0x80 | (c & 63); u = 3; } else { b[0] = 0xf0 | c >> 18; b[1] = 0x80 | (c >> 12 & 63); b[2] = 0x80 | (c >> 6 & 63); b[3] = 0x80 | (c & 63); u = 4; }
        if (cap) { if (k + u > cap) { err(122); return 0; } memcpy(o + k, b, u); } k += u; }
    if (used) *used = 0; return k; }
