/* Windows functions for 64-bit programs. Grows with each program; the 32-bit runtime's logic moves here as it is needed. */
#include "w64.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>
#include <time.h>
#include <errno.h>
typedef struct { pthread_mutex_t *m; } cs64;
W64(KERNEL32, InitializeCriticalSection, void, cs64 *c) { pthread_mutexattr_t a; pthread_mutexattr_init(&a); pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE); c->m = malloc(sizeof *c->m); pthread_mutex_init(c->m, &a); }
W64(KERNEL32, DeleteCriticalSection, void, cs64 *c) { if (c->m) { pthread_mutex_destroy(c->m); free(c->m); c->m = 0; } }
W64(KERNEL32, EnterCriticalSection, void, cs64 *c) { pthread_mutex_lock(c->m); }
W64(KERNEL32, LeaveCriticalSection, void, cs64 *c) { pthread_mutex_unlock(c->m); }
W64(KERNEL32, GetLastError, uint32_t, void) { return *(uint32_t *)(w64_teb() + 0x68); }
W64(KERNEL32, Sleep, void, uint32_t ms) { usleep(ms * 1000); }
/* every module page already has its final protection; mingw start-up only asks so it can patch its own imports */
W64(KERNEL32, VirtualProtect, int, void *p, uint64_t n, uint32_t prot, uint32_t *old) { if (old) *old = 4; return 1; }
static pthread_mutex_t g_lock = PTHREAD_RECURSIVE_MUTEX_INITIALIZER;
W64(msvcrt, _lock, void, int n) { pthread_mutex_lock(&g_lock); }
W64(msvcrt, _unlock, void, int n) { pthread_mutex_unlock(&g_lock); }
W64(msvcrt, _initterm, void, WINAPI64 void (**a)(void), WINAPI64 void (**e)(void)) { for (; a < e; a++) if (*a) (*a)(); }
W64(msvcrt, _errno, int *, void) { return &errno; }
W64(msvcrt, malloc, void *, uint64_t n) { return malloc(n); }
W64(msvcrt, calloc, void *, uint64_t a, uint64_t b) { return calloc(a, b); }
W64(msvcrt, realloc, void *, void *p, uint64_t n) { return realloc(p, n); }
W64(msvcrt, free, void, void *p) { free(p); }
W64(msvcrt, memcpy, void *, void *d, const void *s, uint64_t n) { return memcpy(d, s, n); }
W64(msvcrt, memmove, void *, void *d, const void *s, uint64_t n) { return memmove(d, s, n); }
W64(msvcrt, memset, void *, void *d, int c, uint64_t n) { return memset(d, c, n); }
W64(msvcrt, memchr, const void *, const void *d, int c, uint64_t n) { return memchr(d, c, n); }
W64(msvcrt, strlen, uint64_t, const char *s) { return strlen(s); }
W64(msvcrt, strcmp, int, const char *a, const char *b) { return strcmp(a, b); }
W64(msvcrt, abort, void, void) { abort(); }
W64(msvcrt, _time64, int64_t, int64_t *t) { int64_t v = time(0); if (t) *t = v; return v; }
void *w64_module(const char *), *w64_proc(void *, const char *);
W64(KERNEL32, GetModuleHandleA, void *, const char *n) { return n ? w64_module(n) : 0; }
W64(KERNEL32, GetProcAddress, void *, void *h, const char *n) { return w64_proc(h, n); }
W64(KERNEL32, LoadLibraryW, void *, const uint16_t *n) { char b[128]; int i = 0; for (; n[i] && i < 127; i++) b[i] = (char)n[i]; b[i] = 0; return w64_module(b); }
W64(KERNEL32, IsProcessorFeaturePresent, int, uint32_t f) { return f == 6 || f == 10 || f == 13 || f == 17; }   /* SSE, SSE2, SSE3, XSAVE */
W64(KERNEL32, IsDBCSLeadByteEx, int, uint32_t cp, uint8_t c) { return 0; }
W64(KERNEL32, GetCurrentProcess, void *, void) { return (void *)-1; }
W64(KERNEL32, VirtualQuery, uint64_t, const void *a, uint64_t *i, uint64_t n) {
    if (n < 48) return 0; i[0] = (uint64_t)a & ~0xfffull; i[1] = i[0]; ((uint32_t *)i)[4] = 4; i[3] = 0x1000; ((uint32_t *)i)[8] = 0x1000; ((uint32_t *)i)[9] = 4; ((uint32_t *)i)[10] = 0x1000000; return 48; }
