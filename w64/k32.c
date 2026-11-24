#include "w64.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <pthread.h>
#include <sched.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <time.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/sysctl.h>
#include <mach/mach_time.h>
#include <malloc/malloc.h>
extern const w64_mod *w64_main;
void *w64_module(const char *), *w64_proc(void *, const char *);
#define K(nm, ret, ...) W64(KERNEL32, nm, ret, __VA_ARGS__)
static void err(uint32_t e) { *(uint32_t *)(w64_teb() + 0x68) = e; }
/* handles: 0x100+fd = file; pointers below are objects */
typedef struct { int kind; pthread_t t; int done; uint32_t code; pthread_mutex_t m; pthread_cond_t c; void *f, *arg; int fd; uint64_t size; } obj;
void w64_wake(void);
static void *trun(void *p) { obj *o = p; w64_thread_attach(); uint32_t r = ((WINAPI64 uint32_t (*)(void *))o->f)(o->arg); pthread_mutex_lock(&o->m); o->done = 1; o->code = r; pthread_cond_broadcast(&o->c); pthread_mutex_unlock(&o->m); w64_wake(); return 0; }
uint64_t w64_thread(void *f, void *arg, uint32_t *id, uint64_t stk) {
    obj *o = calloc(1, sizeof *o); o->kind = 1; o->f = f; o->arg = arg; pthread_mutex_init(&o->m, 0); pthread_cond_init(&o->c, 0);
    pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setstacksize(&a, stk < (1 << 20) ? 1 << 20 : (stk + 0xffff) & ~0xffffull); pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&o->t, &a, trun, o)) { free(o); return 0; }
    uint64_t t; pthread_threadid_np(o->t, &t); if (id) *id = (uint32_t)t; return (uint64_t)o; }
K(CreateThread, uint64_t, void *sa, uint64_t stk, void *f, void *arg, uint32_t fl, uint32_t *id) { return w64_thread(f, arg, id, stk); }
uint32_t w64_wait1(void *, uint32_t); void w64_wake(void);
K(WaitForSingleObject, uint32_t, void *o, uint32_t ms) { return w64_wait1(o, ms); }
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
K(GetProcessHeap, void *, void) { return (void *)0x7000; }
K(HeapCreate, void *, uint32_t f, uint64_t a, uint64_t b) { return (void *)0x7010; }
K(HeapDestroy, int, void *h) { return 1; }
K(HeapAlloc, void *, void *h, uint32_t f, uint64_t n) { return f & 8 ? calloc(1, n ? n : 1) : malloc(n ? n : 1); }
K(HeapReAlloc, void *, void *h, uint32_t f, void *p, uint64_t n) { size_t old = malloc_size(p); if (f & 0x10) return n <= old ? p : 0; uint8_t *q = realloc(p, n ? n : 1); if (q && (f & 8) && n > old) memset(q + old, 0, n - old); return q; }
K(HeapFree, int, void *h, uint32_t f, void *p) { free(p); return 1; }
K(LocalAlloc, void *, uint32_t f, uint64_t n) { return f & 0x40 ? calloc(1, n) : malloc(n); }
K(LocalFree, void *, void *p) { free(p); return 0; }
/* reserve and commit are the same here: memory is only used when touched. Placement at 64 KB like Windows. */
static struct { uint64_t a, n; } g_va[4096]; static pthread_mutex_t g_vam = PTHREAD_MUTEX_INITIALIZER;
static int prot(uint32_t p) { switch (p & 0xff) { case 1: return PROT_NONE; case 2: return PROT_READ; case 4: case 8: return PROT_READ | PROT_WRITE; case 0x10: case 0x20: return PROT_READ | PROT_EXEC; default: return -1; } }
K(VirtualAlloc, void *, uint64_t a, uint64_t n, uint32_t t, uint32_t p) {
    int pr = prot(p); if (pr < 0) { fprintf(stderr, "w64: VirtualAlloc writable+executable (run-time code) not supported\n"); err(87); return 0; }
    if (!n || n > 1ull << 46 || a > 1ull << 47) { err(87); return 0; }
    n = ((a & 4095) + n + 4095) & ~4095ull; a &= ~4095ull; pthread_mutex_lock(&g_vam); void *r = 0;
    for (int i = 0; a && i < 4096; i++) if (g_va[i].n && a >= g_va[i].a && a + n <= g_va[i].a + g_va[i].n) { if ((t & 0x1000) && mprotect((void *)a, n, pr) == 0) r = (void *)a; pthread_mutex_unlock(&g_vam); return r; }
    if (a) { uint64_t w = a; r = mmap((void *)w, n, t & 0x1000 ? pr : PROT_NONE, MAP_ANON | MAP_PRIVATE, -1, 0); if (r != (void *)w) { if (r != MAP_FAILED) munmap(r, n); r = 0; } }
    else { uint8_t *m = mmap(0, n + 0x10000, PROT_NONE, MAP_ANON | MAP_PRIVATE, -1, 0); if (m != MAP_FAILED) { uint64_t b = ((uint64_t)m + 0xffff) & ~0xffffull; if (b > (uint64_t)m) munmap(m, b - (uint64_t)m); uint64_t e = (uint64_t)m + n + 0x10000; if (e > b + n) munmap((void *)(b + n), e - b - n); if (t & 0x1000) mprotect((void *)b, n, pr); r = (void *)b; } }
    if (r) { int i = 0; while (i < 4096 && g_va[i].n) i++; if (i < 4096) { g_va[i].a = (uint64_t)r; g_va[i].n = n; } } else err(8);
    pthread_mutex_unlock(&g_vam); return r; }
K(VirtualFree, int, uint64_t a, uint64_t n, uint32_t t) { int ok = 0; pthread_mutex_lock(&g_vam); for (int i = 0; i < 4096; i++) if (g_va[i].n && a >= g_va[i].a && a < g_va[i].a + g_va[i].n) { if (t & 0x8000) { munmap((void *)g_va[i].a, g_va[i].n); g_va[i].n = 0; } else { uint64_t end = g_va[i].a + g_va[i].n, s = a & ~4095ull, e; if (!n) { s = g_va[i].a; e = end; } else { if (n > end - a) break; e = (a + n + 4095) & ~4095ull; } if (mmap((void *)s, e - s, PROT_NONE, MAP_ANON | MAP_PRIVATE | MAP_FIXED, -1, 0) == MAP_FAILED) break; } ok = 1; break; } pthread_mutex_unlock(&g_vam); return ok; }
K(DisableThreadLibraryCalls, int, void *h) { return 1; }
K(GetEnvironmentVariableA, uint32_t, const char *n, char *b, uint32_t c) { const char *v = getenv(n); if (!v) { err(203); return 0; } return snprintf(b, c, "%s", v); }
K(OutputDebugStringA, void, const char *s) { fprintf(stderr, "%s", s); }
K(GetVersion, uint32_t, void) { return 0x4a61000a; }
K(lstrcmpiA, int, const char *a, const char *b) { return strcasecmp(a, b); }
W64(advapi32, RegOpenKeyExA, int, void *k, const char *s, uint32_t o, uint32_t a, void **h) { return 2; }
W64(advapi32, RegOpenKeyExW, int, void *k, const void *s, uint32_t o, uint32_t a, void **h) { return 2; }
W64(advapi32, RegCloseKey, int, void *k) { return 0; }
K(GetFullPathNameA, uint32_t, const char *n, uint32_t c, char *b, char **fp) { char t[1024]; int k = snprintf(t, 1024, n[0] && n[1] == ':' ? "%s" : "C:\\daisy\\%s", n); for (char *q = t; *q; q++) if (*q == '/') *q = '\\'; if (!b || c <= (uint32_t)k) return k + 1; strcpy(b, t); if (fp) { char *r = strrchr(b, '\\'); *fp = r ? r + 1 : b; } return k; }
K(LCMapStringW, int, uint32_t l, uint32_t f, const uint16_t *s, int n, uint16_t *o, int c) { if (n < 0) { n = 0; while (s[n]) n++; n++; } if (!c) return n; if (c < n) { err(122); return 0; } for (int i = 0; i < n && i < c; i++) o[i] = s[i] < 128 ? (f & 0x100 ? tolower(s[i]) : f & 0x200 ? toupper(s[i]) : s[i]) : s[i]; return n; }
/* files: C:\daisy is the program's folder (W64_ROOT, default the current directory); handles are 0x100 + descriptor */
static int hpath(const char *w, char *o, int n) { const char *r = getenv("W64_ROOT"); int k; if (!strncmp(w, "\\\\?\\", 4)) w += 4; if (!strncasecmp(w, "C:\\daisy\\", 9) || !strncasecmp(w, "C:/daisy/", 9)) k = snprintf(o, n, "%s/%s", r ? r : ".", w + 9); else k = snprintf(o, n, "%s", w[0] && w[1] == ':' ? w + 2 : w); if (k < 0 || k >= n) { err(206); return 0; } for (char *q = o; *q; q++) if (*q == '\\') *q = '/'; return 1; }
int w64_hpath(const char *w, char *o, int n) { return hpath(w, o, n); }
static int wide(const uint16_t *w, char *o, int n) { if (!w || !w_KERNEL32_WideCharToMultiByte(65001, 0, w, -1, (uint8_t *)o, n, 0, 0)) { err(206); return 0; } return 1; }
static void herr(void) { err(errno == ENOENT ? 2 : errno == EACCES ? 5 : errno == EEXIST ? 80 : errno == ENOTDIR ? 3 : 31); }
static uint64_t cfile(const char *w, uint32_t acc, uint32_t disp) {
    char p[1024]; if (!hpath(w, p, 1024)) return ~0ull; int fl = (acc & 0x40000000) || (acc & 2) ? ((acc & 0x80000000) || (acc & 1) ? O_RDWR : O_WRONLY) : O_RDONLY;
    if (acc & 0x10000000) fl = O_RDWR;
    int had = access(p, F_OK) == 0; if (disp == 1) fl |= O_CREAT | O_EXCL; else if (disp == 2) fl |= O_CREAT | O_TRUNC; else if (disp == 4) fl |= O_CREAT; else if (disp == 5) fl |= O_TRUNC;
    int d = open(p, fl, 0644); if (d < 0) { herr(); return ~0ull; } err(had && (disp == 2 || disp == 4) ? 183 : 0); return 0x100 + d; }
K(CreateFileA, uint64_t, const char *n, uint32_t acc, uint32_t sh, void *sa, uint32_t disp, uint32_t fl, void *t) { return cfile(n, acc, disp); }
K(CreateFileW, uint64_t, const uint16_t *n, uint32_t acc, uint32_t sh, void *sa, uint32_t disp, uint32_t fl, void *t) { char b[1024]; if (!wide(n, b, 1024)) return ~0ull; return cfile(b, acc, disp); }
#define FD(h) ((int)(h) - 0x100)
K(ReadFile, int, uint64_t h, void *b, uint32_t n, uint32_t *got, uint64_t *ov) { ssize_t r = ov ? pread(FD(h), b, n, ov[2]) : read(FD(h), b, n); if (got) *got = r < 0 ? 0 : (uint32_t)r; if (r < 0) { herr(); return 0; } if (ov) { ov[0] = 0; ov[1] = r; if (!r && n) { err(38); return 0; } } return 1; }
K(WriteFile, int, uint64_t h, const void *b, uint32_t n, uint32_t *got, uint64_t *ov) { ssize_t r = ov ? pwrite(FD(h), b, n, ov[2]) : write(FD(h), b, n); if (got) *got = r < 0 ? 0 : (uint32_t)r; if (r < 0) { herr(); return 0; } return 1; }
K(GetFileSizeEx, int, uint64_t h, int64_t *o) { struct stat s; if (fstat(FD(h), &s)) { herr(); return 0; } *o = s.st_size; return 1; }
K(GetFileSize, uint32_t, uint64_t h, uint32_t *hi) { struct stat s; if (fstat(FD(h), &s)) { herr(); return ~0u; } if (hi) *hi = (uint32_t)(s.st_size >> 32); err(0); return (uint32_t)s.st_size; }
K(SetFilePointer, uint32_t, uint64_t h, int32_t lo, int32_t *hi, uint32_t m) { int64_t o = hi ? (int64_t)*hi << 32 | (uint32_t)lo : lo; off_t r = lseek(FD(h), o, m); if (r < 0) { err(131); return ~0u; } if (hi) *hi = (int32_t)(r >> 32); err(0); return (uint32_t)r; }
K(SetFilePointerEx, int, uint64_t h, int64_t o, int64_t *n, uint32_t m) { off_t r = lseek(FD(h), o, m); if (r < 0) { err(131); return 0; } if (n) *n = r; return 1; }
K(DeleteFileW, int, const uint16_t *n) { char b[1024], p[1024]; if (!wide(n, b, 1024) || !hpath(b, p, 1024)) return 0; if (unlink(p)) { herr(); return 0; } return 1; }
typedef struct { int kind, fd; uint64_t size; uint32_t prot; } mapobj;
static uint64_t cmap(uint64_t h, uint32_t p, uint64_t n) { mapobj *o = calloc(1, sizeof *o); o->kind = 5; o->prot = p & 0xff; if (h == ~0ull) { char t[] = "/tmp/w64mapXXXXXX"; o->fd = mkstemp(t); unlink(t); if (ftruncate(o->fd, n)) { close(o->fd); free(o); err(8); return 0; } } else { struct stat s; o->fd = dup(FD(h)); fstat(o->fd, &s); if (!n) n = s.st_size; else if (n > (uint64_t)s.st_size && p == 4 && ftruncate(o->fd, n)) { herr(); return 0; } if (!n) { close(o->fd); free(o); err(1006); return 0; } } o->size = n; err(0); return (uint64_t)o; }
K(CreateFileMappingA, uint64_t, uint64_t h, void *sa, uint32_t p, uint32_t hi, uint32_t lo, const void *n) { return cmap(h, p, (uint64_t)hi << 32 | lo); }
K(CreateFileMappingW, uint64_t, uint64_t h, void *sa, uint32_t p, uint32_t hi, uint32_t lo, const void *n) { return cmap(h, p, (uint64_t)hi << 32 | lo); }
static struct { void *p; uint64_t n; } g_mv[1024]; static pthread_mutex_t g_mvm = PTHREAD_MUTEX_INITIALIZER;
static void *mview(mapobj *o, uint32_t acc, uint64_t off, uint64_t n) { if (off & 0xffff) { err(1132); return 0; } if (!n) n = o->size - off; void *r = mmap(0, n, acc & 3 ? PROT_READ | PROT_WRITE : PROT_READ, acc & 1 ? MAP_PRIVATE : MAP_SHARED, o->fd, off); if (r == MAP_FAILED) { err(8); return 0; } pthread_mutex_lock(&g_mvm); for (int i = 0; i < 1024; i++) if (!g_mv[i].p) { g_mv[i].p = r; g_mv[i].n = n; break; } pthread_mutex_unlock(&g_mvm); return r; }
K(MapViewOfFile, void *, mapobj *o, uint32_t acc, uint32_t hi, uint32_t lo, uint64_t n) { return mview(o, acc, (uint64_t)hi << 32 | lo, n); }
K(MapViewOfFileEx, void *, mapobj *o, uint32_t acc, uint32_t hi, uint32_t lo, uint64_t n, void *at) { return mview(o, acc, (uint64_t)hi << 32 | lo, n); }
K(UnmapViewOfFile, int, void *p) { int ok = 0; pthread_mutex_lock(&g_mvm); for (int i = 0; i < 1024; i++) if (g_mv[i].p == p) { munmap(p, g_mv[i].n); g_mv[i].p = 0; ok = 1; break; } pthread_mutex_unlock(&g_mvm); return ok; }
K(FlushViewOfFile, int, void *p, uint64_t n) { return !msync(p, n, MS_SYNC); }
/* events, semaphores, mutexes and waiting on any mix of them: one lock, one condition */
typedef struct { int kind, manual, sig, max; pthread_t owner; int depth; } sobj; static pthread_mutex_t g_sm = PTHREAD_MUTEX_INITIALIZER; static pthread_cond_t g_sc = PTHREAD_COND_INITIALIZER;
#define EV 10
static uint64_t mkev(int man, int init) { sobj *o = calloc(1, sizeof *o); o->kind = EV; o->manual = man; o->sig = init; err(0); return (uint64_t)o; }
static int known(void *h) { uint64_t v = (uint64_t)h; return v > 0x10000 && v != ~0ull; }
static int tryw(void *h) { sobj *s = h; if (s->kind == 1) return ((obj *)h)->done; if (s->kind == EV) { if (!s->sig) return 0; if (!s->manual) s->sig = 0; return 1; } if (s->kind == EV + 1) { if (!s->sig) return 0; s->sig--; return 1; } if (s->kind == EV + 2) { if (s->depth && !pthread_equal(s->owner, pthread_self())) return 0; s->owner = pthread_self(); s->depth++; return 1; } return 0; }
static int peekw(void *h) { sobj *s = h; if (s->kind == 1) return ((obj *)h)->done; if (s->kind == EV + 2) return !s->depth || pthread_equal(s->owner, pthread_self()); return s->sig > 0; }
static uint32_t waitn(uint32_t n, void **h, int all, uint32_t ms) {
    for (uint32_t i = 0; i < n; i++) if (!known(h[i])) { err(6); return ~0u; }
    uint64_t end = ms == ~0u ? ~0ull : clock_gettime_nsec_np(CLOCK_UPTIME_RAW) + ms * 1000000ull; pthread_mutex_lock(&g_sm);
    for (;;) { if (all) { uint32_t i = 0; while (i < n && peekw(h[i])) i++; if (i == n) { for (i = 0; i < n; i++) tryw(h[i]); pthread_mutex_unlock(&g_sm); return 0; } } else for (uint32_t i = 0; i < n; i++) if (tryw(h[i])) { pthread_mutex_unlock(&g_sm); return i; }
        uint64_t now = clock_gettime_nsec_np(CLOCK_UPTIME_RAW); if (now >= end) { pthread_mutex_unlock(&g_sm); return 258; } uint64_t d = end - now; if (d > 100000000) d = 100000000; struct timespec ts = {0, (long)d}; pthread_cond_timedwait_relative_np(&g_sc, &g_sm, &ts); } }
void w64_wake(void) { pthread_mutex_lock(&g_sm); pthread_cond_broadcast(&g_sc); pthread_mutex_unlock(&g_sm); }
uint32_t w64_wait1(void *h, uint32_t ms) { return waitn(1, &h, 0, ms); }
K(WaitForMultipleObjects, uint32_t, uint32_t n, void **h, int all, uint32_t ms) { return waitn(n, h, all, ms); }
K(WaitForSingleObjectEx, uint32_t, void *h, uint32_t ms, int al) { return waitn(1, &h, 0, ms); }
K(CreateEventA, uint64_t, void *s, int m, int i, const void *n) { return mkev(m, i); }
K(CreateEventW, uint64_t, void *s, int m, int i, const void *n) { return mkev(m, i); }
K(SetEvent, int, sobj *o) { pthread_mutex_lock(&g_sm); o->sig = 1; pthread_cond_broadcast(&g_sc); pthread_mutex_unlock(&g_sm); return 1; }
K(ResetEvent, int, sobj *o) { pthread_mutex_lock(&g_sm); o->sig = 0; pthread_mutex_unlock(&g_sm); return 1; }
static uint64_t mksem(int i, int m) { sobj *o = calloc(1, sizeof *o); o->kind = EV + 1; o->sig = i; o->max = m; err(0); return (uint64_t)o; }
K(CreateSemaphoreA, uint64_t, void *s, int i, int m, const void *n) { return mksem(i, m); }
K(CreateSemaphoreW, uint64_t, void *s, int i, int m, const void *n) { return mksem(i, m); }
K(ReleaseSemaphore, int, sobj *o, int n, int32_t *p) { pthread_mutex_lock(&g_sm); int ok = o->sig + n <= o->max; if (p) *p = o->sig; if (ok) { o->sig += n; pthread_cond_broadcast(&g_sc); } pthread_mutex_unlock(&g_sm); if (!ok) err(298); return ok; }
static uint64_t mkmtx(int own) { sobj *o = calloc(1, sizeof *o); o->kind = EV + 2; if (own) { o->owner = pthread_self(); o->depth = 1; } err(0); return (uint64_t)o; }
K(CreateMutexA, uint64_t, void *s, int own, const void *n) { return mkmtx(own); }
K(CreateMutexW, uint64_t, void *s, int own, const void *n) { return mkmtx(own); }
K(ReleaseMutex, int, sobj *o) { pthread_mutex_lock(&g_sm); int ok = o->depth && pthread_equal(o->owner, pthread_self()); if (ok && !--o->depth) pthread_cond_broadcast(&g_sc); pthread_mutex_unlock(&g_sm); if (!ok) err(288); return ok; }
K(InitializeCriticalSectionEx, int, pthread_mutex_t **c, uint32_t n, uint32_t f) { return w_KERNEL32_InitializeCriticalSectionAndSpinCount(c, n); }
K(TryEnterCriticalSection, int, pthread_mutex_t **c) { return !pthread_mutex_trylock(*c); }
/* slim locks: the program's 8 bytes hold a pointer, made on first use */
static pthread_rwlock_t *srw(void **v) { static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER; if (!__atomic_load_n(v, __ATOMIC_ACQUIRE)) { pthread_mutex_lock(&m); if (!*v) { pthread_rwlock_t *r = malloc(sizeof *r); pthread_rwlock_init(r, 0); __atomic_store_n(v, r, __ATOMIC_RELEASE); } pthread_mutex_unlock(&m); } return *v; }
K(InitializeSRWLock, void, void **v) { *v = 0; }
K(AcquireSRWLockExclusive, void, void **v) { pthread_rwlock_wrlock(srw(v)); }
K(ReleaseSRWLockExclusive, void, void **v) { pthread_rwlock_unlock(srw(v)); }
K(AcquireSRWLockShared, void, void **v) { pthread_rwlock_rdlock(srw(v)); }
K(ReleaseSRWLockShared, void, void **v) { pthread_rwlock_unlock(srw(v)); }
K(SwitchToThread, int, void) { sched_yield(); return 1; }
K(SetThreadPriority, int, void *t, int p) { return 1; }
K(GetCurrentThread, void *, void) { return (void *)-2; }
K(GetModuleHandleExW, int, uint32_t f, const void *n, void **o) { const w64_mod *w64_mod_at(uint64_t); const w64_mod *m = f & 4 ? w64_mod_at((uint64_t)n) : w64_main; *o = m ? (void *)m->base : 0; return m != 0; }

/* ---- second group for whole games */
int w64_wide(const uint16_t *w, char *o, int n) { return wide(w, o, n); }
static uint32_t attrs(const char *p) { struct stat s; if (stat(p, &s)) { herr(); return ~0u; } return S_ISDIR(s.st_mode) ? 0x10 : 0x80; }
K(GetFileAttributesW, uint32_t, const uint16_t *n) { char b[1024], p[1024]; return wide(n, b, 1024) && hpath(b, p, 1024) ? attrs(p) : ~0u; }
K(GetFileAttributesA, uint32_t, const char *n) { char p[1024]; return hpath(n, p, 1024) ? attrs(p) : ~0u; }
static uint64_t ft(time_t t) { return t * 10000000ull + 116444736000000000ull; }
K(GetFileAttributesExW, int, const uint16_t *n, int l, uint8_t *o) { char b[1024], p[1024]; struct stat s; if (!wide(n, b, 1024) || !hpath(b, p, 1024)) return 0; if (stat(p, &s)) { herr(); return 0; } uint32_t a = S_ISDIR(s.st_mode) ? 0x10 : 0x80, hi = (uint32_t)(s.st_size >> 32), lo = (uint32_t)s.st_size; uint64_t t[3] = {ft(s.st_ctime), ft(s.st_atime), ft(s.st_mtime)}; memcpy(o, &a, 4); memcpy(o + 4, t, 24); memcpy(o + 28, &hi, 4); memcpy(o + 32, &lo, 4); return 1; }
static int mkd(const char *p) { if (mkdir(p, 0755)) { if (errno == EEXIST) err(183); else herr(); return 0; } return 1; }
K(CreateDirectoryA, int, const char *n, void *s) { char p[1024]; return hpath(n, p, 1024) && mkd(p); }
K(CreateDirectoryW, int, const uint16_t *n, void *s) { char b[1024], p[1024]; return wide(n, b, 1024) && hpath(b, p, 1024) && mkd(p); }
K(RemoveDirectoryA, int, const char *n) { char p[1024]; return hpath(n, p, 1024) && !rmdir(p); }
K(RemoveDirectoryW, int, const uint16_t *n) { char b[1024], p[1024]; return wide(n, b, 1024) && hpath(b, p, 1024) && !rmdir(p); }
K(DeleteFileA, int, const char *n) { char p[1024]; if (!hpath(n, p, 1024) || unlink(p)) { herr(); return 0; } return 1; }
static int mv(const uint16_t *a, const uint16_t *b) { char x[1024], y[1024], p[1024], q[1024]; if (!wide(a, x, 1024) || !wide(b, y, 1024) || !hpath(x, p, 1024) || !hpath(y, q, 1024)) return 0; if (rename(p, q)) { herr(); return 0; } return 1; }
K(MoveFileW, int, const uint16_t *a, const uint16_t *b) { return mv(a, b); }
K(MoveFileExW, int, const uint16_t *a, const uint16_t *b, uint32_t f) { return mv(a, b); }
#include <copyfile.h>
K(CopyFileW, int, const uint16_t *a, const uint16_t *b, int f) { char x[1024], y[1024], p[1024], q[1024]; if (!wide(a, x, 1024) || !wide(b, y, 1024) || !hpath(x, p, 1024) || !hpath(y, q, 1024)) return 0; if ((f && access(q, F_OK) == 0) || copyfile(p, q, 0, COPYFILE_DATA)) { herr(); return 0; } return 1; }
K(SetEndOfFile, int, uint64_t h) { off_t o = lseek(FD(h), 0, SEEK_CUR); return o >= 0 && !ftruncate(FD(h), o); }
K(FlushFileBuffers, int, uint64_t h) { return 1; }
K(GetStdHandle, uint64_t, uint32_t n) { return 0x100 + (n == 0xfffffff6u ? 0 : n == 0xfffffff5u ? 1 : 2); }
static void putwide(const uint16_t *w, uint32_t n) { for (uint32_t i = 0; i < n; i++) fputc(w[i] < 128 ? w[i] : '?', stderr); }
K(WriteConsoleW, int, void *h, const uint16_t *s, uint32_t n, uint32_t *g, void *r) { putwide(s, n); if (g) *g = n; return 1; }
K(WriteConsoleA, int, void *h, const char *s, uint32_t n, uint32_t *g, void *r) { fwrite(s, 1, n, stderr); if (g) *g = n; return 1; }
K(OutputDebugStringW, void, const uint16_t *s) { uint32_t n = 0; while (s[n]) n++; putwide(s, n); }
K(AttachConsole, int, uint32_t p) { err(6); return 0; }
/* find files in one folder with a * or ? pattern */
#include <fnmatch.h>
#include <dirent.h>
typedef struct { int kind; DIR *d; char pat[256], dir[1024]; } fobj;
static int fnext(fobj *f, uint8_t *o, int w) { struct dirent *e; while ((e = readdir(f->d))) { if (fnmatch(f->pat, e->d_name, FNM_CASEFOLD)) continue; char p[2048]; struct stat s; snprintf(p, 2048, "%s/%s", f->dir, e->d_name); if (stat(p, &s)) continue; memset(o, 0, w ? 592 : 320); uint32_t a = S_ISDIR(s.st_mode) ? 0x10 : 0x80, hi = (uint32_t)(s.st_size >> 32), lo = (uint32_t)s.st_size; uint64_t t[3] = {ft(s.st_ctime), ft(s.st_atime), ft(s.st_mtime)}; memcpy(o, &a, 4); memcpy(o + 4, t, 24); memcpy(o + 28, &hi, 4); memcpy(o + 32, &lo, 4); if (w) w_KERNEL32_MultiByteToWideChar(65001, 0, (uint8_t *)e->d_name, -1, (uint16_t *)(o + 44), 260); else strncpy((char *)o + 44, e->d_name, 259); return 1; } err(18); return 0; }
static uint64_t ffirst(const char *n, uint8_t *o, int w) { char p[1024]; if (!hpath(n, p, 1024)) return ~0ull; fobj *f = calloc(1, sizeof *f); char *s = strrchr(p, '/'); snprintf(f->pat, 256, "%s", s ? s + 1 : p); if (s) { *s = 0; snprintf(f->dir, 1024, "%s", p); } else strcpy(f->dir, "."); if (!strcmp(f->pat, "*.*")) strcpy(f->pat, "*"); f->d = opendir(f->dir); if (!f->d) { free(f); err(3); return ~0ull; } if (!fnext(f, o, w)) { closedir(f->d); free(f); err(2); return ~0ull; } return (uint64_t)f; }
K(FindFirstFileA, uint64_t, const char *n, uint8_t *o) { return ffirst(n, o, 0); }
K(FindFirstFileW, uint64_t, const uint16_t *n, uint8_t *o) { char b[1024]; return wide(n, b, 1024) ? ffirst(b, o, 1) : ~0ull; }
K(FindNextFileA, int, fobj *f, uint8_t *o) { return fnext(f, o, 0); }
K(FindNextFileW, int, fobj *f, uint8_t *o) { return fnext(f, o, 1); }
K(FindClose, int, fobj *f) { closedir(f->d); free(f); return 1; }
K(GetFullPathNameW, uint32_t, const uint16_t *n, uint32_t c, uint16_t *o, uint16_t **fp) { char b[1024], t[1100]; if (!wide(n, b, 1024)) return 0; int k = snprintf(t, 1100, b[0] && b[1] == ':' ? "%s" : b[0] == '\\' || b[0] == '/' ? "C:%s" : "C:\\daisy\\%s", b); for (char *q = t; *q; q++) if (*q == '/') *q = '\\'; if (!o || c <= (uint32_t)k) return k + 1; w_KERNEL32_MultiByteToWideChar(65001, 0, (uint8_t *)t, -1, o, c); if (fp) { uint16_t *r = o; for (uint16_t *q = o; *q; q++) if (*q == '\\') r = q + 1; *fp = r; } return k; }
K(GetTempPathW, uint32_t, uint32_t n, uint16_t *o) { return w_KERNEL32_MultiByteToWideChar(65001, 0, (uint8_t *)"C:\\tmp\\", -1, o, n) - 1; }
K(GetCurrentDirectoryW, uint32_t, uint32_t n, uint16_t *o) { return w_KERNEL32_MultiByteToWideChar(65001, 0, (uint8_t *)"C:\\daisy", -1, o, n) - 1; }
extern int w64_argc; extern char **w64_argv; static uint16_t g_cmdw[4096]; static char g_cmda[4096];
const char *w64_cmdline(void) { if (!g_cmda[0]) { int k = snprintf(g_cmda, 4096, "\"C:\\daisy\\%s\"", w64_main ? w64_main->name : "app.exe"); for (int i = 1; i < w64_argc && k < 4000; i++) k += snprintf(g_cmda + k, 4096 - k, strchr(w64_argv[i], ' ') ? " \"%s\"" : " %s", w64_argv[i]); for (int i = 0; i <= k; i++) g_cmdw[i] = (uint8_t)g_cmda[i]; } return g_cmda; }
K(GetCommandLineA, const char *, void) { return w64_cmdline(); }
K(GetCommandLineW, const uint16_t *, void) { w64_cmdline(); return g_cmdw; }
K(GetStartupInfoA, void, uint8_t *o) { memset(o, 0, 104); o[0] = 104; }
K(GetStartupInfoW, void, uint8_t *o) { memset(o, 0, 104); o[0] = 104; }
K(GetNativeSystemInfo, void, uint32_t *s) { w_KERNEL32_GetSystemInfo(s); }
K(ExitProcess, void, uint32_t c) { exit(c); }
K(IsDebuggerPresent, int, void) { return 0; }
K(SetErrorMode, uint32_t, uint32_t m) { return 0; }
K(MulDiv, int, int a, int b, int c) { if (!c) return -1; int64_t p = (int64_t)a * b; return (int)((p + (p < 0 ? -1 : 1) * (c < 0 ? -c : c) / 2) / c); }
K(LoadLibraryA, void *, const char *n) { void *h = w64_module(n); if (!h) err(126); return h; }
K(SetThreadExecutionState, uint32_t, uint32_t f) { return 0x80000000u; }
K(GetSystemPowerStatus, int, uint8_t *o) { memset(o, 0, 12); o[0] = 1; o[1] = 128; o[2] = 255; return 1; }
K(VerSetConditionMask, uint64_t, uint64_t m, uint32_t t, uint8_t c) { return m | c; }
K(VerifyVersionInfoA, int, void *i, uint32_t t, uint64_t m) { return 1; }
K(VerifyVersionInfoW, int, void *i, uint32_t t, uint64_t m) { return 1; }
K(VirtualLock, int, void *p, uint64_t n) { return !mlock(p, n); }
K(VirtualUnlock, int, void *p, uint64_t n) { return !munlock(p, n); }
K(GlobalAlloc, void *, uint32_t f, uint64_t n) { return f & 0x40 ? calloc(1, n) : malloc(n); }
K(GlobalLock, void *, void *p) { return p; }
K(GlobalUnlock, int, void *p) { return 1; }
K(GlobalFree, void *, void *p) { free(p); return 0; }
K(GetExitCodeThread, int, obj *o, uint32_t *c) { *c = o->done ? o->code : 259; return 1; }
K(SleepEx, uint32_t, uint32_t ms, int a) { usleep(ms * 1000); return 0; }
K(EnumResourceNamesW, int, void *m, void *t, void *f, int64_t l) { err(1813); return 0; }
K(SetEnvironmentVariableA, int, const char *n, const char *v) { return v ? !setenv(n, v, 1) : !unsetenv(n); }
K(GetLocaleInfoA, int, uint32_t l, uint32_t t, char *o, int n) { const char *v = (t & 0xffff) == 0x59 ? "en" : (t & 0xffff) == 0x5a ? "US" : "en"; if (n) snprintf(o, n, "%s", v); return (int)strlen(v) + 1; }
K(GetTimeZoneInformation, uint32_t, uint8_t *o) { memset(o, 0, 172); time_t t = time(0); struct tm *l = localtime(&t); int32_t b = (int32_t)(-l->tm_gmtoff / 60); memcpy(o, &b, 4); return 0; }
K(GetSystemTime, void, uint16_t *o) { struct timeval v; gettimeofday(&v, 0); struct tm *t = gmtime(&v.tv_sec); o[0] = t->tm_year + 1900; o[1] = t->tm_mon + 1; o[2] = t->tm_wday; o[3] = t->tm_mday; o[4] = t->tm_hour; o[5] = t->tm_min; o[6] = t->tm_sec; o[7] = v.tv_usec / 1000; }
K(SystemTimeToFileTime, int, const uint16_t *s, uint64_t *f) { struct tm t = {0}; t.tm_year = s[0] - 1900; t.tm_mon = s[1] - 1; t.tm_mday = s[3]; t.tm_hour = s[4]; t.tm_min = s[5]; t.tm_sec = s[6]; *f = ft(timegm(&t)) + s[7] * 10000ull; return 1; }
K(FormatMessageW, uint32_t, uint32_t f, void *s, uint32_t e, uint32_t l, uint16_t *b, uint32_t n, void *a) { char t[64]; int k = snprintf(t, 64, "Windows error %u", e); if (f & 0x100) { uint16_t *q = calloc(64, 2); for (int i = 0; i <= k; i++) q[i] = t[i]; *(uint16_t **)b = q; return k; } if ((uint32_t)k >= n) return 0; for (int i = 0; i <= k; i++) b[i] = t[i]; return k; }
K(GetDiskFreeSpaceExW, int, const void *p, uint64_t *a, uint64_t *b, uint64_t *c) { uint64_t v = 8ull << 30; if (a) *a = v; if (b) *b = v * 4; if (c) *c = v; return 1; }
K(CreateWaitableTimerA, uint64_t, void *s, int m, const void *n) { return mkev(m, 0); }
K(SetWaitableTimer, int, void *h, const int64_t *d, int p, void *f, void *a, int r) { return 1; }
K(CreateIoCompletionPort, uint64_t, uint64_t f, uint64_t p, uint64_t k, uint32_t n) { return p ? p : mkev(0, 0); }
K(PostQueuedCompletionStatus, int, sobj *o, uint32_t n, uint64_t k, void *v) { return w_KERNEL32_SetEvent(o); }
K(CompareStringA, int, uint32_t l, uint32_t f, const char *a, int n, const char *b, int m) { int la = n < 0 ? (int)strlen(a) : n, lb = m < 0 ? (int)strlen(b) : m, k = la < lb ? la : lb, r = f & 1 ? strncasecmp(a, b, k) : strncmp(a, b, k); if (!r) r = la - lb; return r < 0 ? 1 : r > 0 ? 3 : 2; }
