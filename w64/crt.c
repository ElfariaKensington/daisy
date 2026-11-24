/* The C runtime names 64-bit programs import (msvcrt and the api-ms-win-crt family). Windows long is 32-bit. */
#include "w64.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <wchar.h>
#include <wctype.h>
#include <math.h>
#include <time.h>
#include <locale.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <signal.h>
#include <pthread.h>
#include <sys/stat.h>
#include <utime.h>
typedef __builtin_ms_va_list mva;
extern int w64_argc; extern char **w64_argv;
static char *path(const char *p) { static __thread char b[4][1024]; static __thread int k; char *o = b[k++ & 3]; snprintf(o, 1024, "%s", p); for (char *q = o; *q; q++) if (*q == '\\') *q = '/'; if (o[0] && o[1] == ':') memmove(o, o + 2, strlen(o + 2) + 1); return o; }
/* printf with Windows rules: l is 32-bit, I64/ll/z/t/j/I are 64-bit, %s in a narrow format is narrow, %S/%ls is wide */
static int vfmt(char *out, size_t cap, const char *f, mva ap) {
    size_t n = 0; char sp[64], tmp[512];
#define PUT(c) do { if (n + 1 < cap) out[n] = (c); n++; } while (0)
    for (; *f; f++) {
        if (*f != '%') { PUT(*f); continue; }
        const char *s = f++; int k = 0; sp[k++] = '%';
        while (*f && strchr("-+ #0", *f) && k < 20) sp[k++] = *f++;
        for (int part = 0; part < 2; part++) {
            if (part) { if (*f != '.') break; sp[k++] = *f++; }
            if (*f == '*') { f++; k += snprintf(sp + k, 14, "%d", __builtin_va_arg(ap, int)); } else while (isdigit(*f) && k < 40) sp[k++] = *f++;
        }
        int w = 0, wide = 0;
        for (;;) { if (!strncmp(f, "I64", 3)) { w = 8; f += 3; } else if (!strncmp(f, "I32", 3)) f += 3; else if (!strncmp(f, "ll", 2)) { w = 8; f += 2; }
            else if (*f == 'z' || *f == 't' || *f == 'j' || *f == 'I') { w = 8; f++; } else if (*f == 'l' || *f == 'w') { wide = 1; f++; } else if (*f == 'h') { w = f[1] == 'h' ? 1 : 2; f += w == 1 ? 2 : 1; } else if (*f == 'L') f++; else break; }
        const char *r = tmp; char *big = 0; int len = 0;
        switch (*f) {
            case 'd': case 'i': { int64_t v = w == 8 ? __builtin_va_arg(ap, int64_t) : __builtin_va_arg(ap, int32_t); if (w == 2) v = (int16_t)v; if (w == 1) v = (int8_t)v; strcpy(sp + k, "lld"); len = snprintf(tmp, 512, sp, v); break; }
            case 'u': case 'x': case 'X': case 'o': { uint64_t v = w == 8 ? __builtin_va_arg(ap, uint64_t) : __builtin_va_arg(ap, uint32_t); if (w == 2) v = (uint16_t)v; if (w == 1) v = (uint8_t)v; snprintf(sp + k, 8, "ll%c", *f); len = snprintf(tmp, 512, sp, v); break; }
            case 'p': len = snprintf(tmp, 512, "%016llX", __builtin_va_arg(ap, uint64_t)); break;
            case 'c': case 'C': sp[k] = 'c'; sp[k + 1] = 0; len = snprintf(tmp, 512, sp, __builtin_va_arg(ap, int)); break;
            case 'e': case 'E': case 'f': case 'F': case 'g': case 'G': case 'a': case 'A': sp[k] = *f; sp[k + 1] = 0; len = asprintf(&big, sp, __builtin_va_arg(ap, double)); r = big; break;
            case 'S': wide = !wide; /* fall through */
            case 's': { const char *v = __builtin_va_arg(ap, const char *); char *nar = 0;
                if (v && wide) { const uint16_t *u = (void *)v; size_t l = 0; while (u[l]) l++; nar = malloc(l * 3 + 1); char *q = nar; for (size_t i = 0; i < l; i++) { uint32_t c = u[i]; if (c < 0x80) *q++ = c; else if (c < 0x800) { *q++ = 0xc0 | c >> 6; *q++ = 0x80 | (c & 63); } else { *q++ = 0xe0 | c >> 12; *q++ = 0x80 | (c >> 6 & 63); *q++ = 0x80 | (c & 63); } } *q = 0; v = nar; }
                strcpy(sp + k, "s"); len = asprintf(&big, sp, v ? v : "(null)"); r = big; free(nar); break; }
            case 'n': __builtin_va_arg(ap, int *); continue;
            case '%': PUT('%'); continue;
            default: for (; s <= f && *s; s++) PUT(*s); if (!*f) f--; continue;
        }
        for (int i = 0; i < len; i++) PUT(r[i]);
        free(big);
    }
    if (cap) out[n < cap ? n : cap - 1] = 0;
    return (int)n;
}
static uint8_t g_iob[3][48];
static FILE *F(void *p) { if (p == g_iob[0]) return stdin; if (p == g_iob[1]) return stdout; if (p == g_iob[2]) return stderr; return p; }
static void *Fo(FILE *f) { return f == stdin ? (void *)g_iob[0] : f == stdout ? g_iob[1] : f == stderr ? g_iob[2] : (void *)f; }
static int vfpr(void *f, const char *fmt, mva ap) { mva b; __builtin_ms_va_copy(b, ap); int n = vfmt(0, 0, fmt, b); char *s = malloc(n + 1); vfmt(s, n + 1, fmt, ap); fwrite(s, 1, n, F(f)); free(s); return n; }
#define C(nm, ret, ...) W64(msvcrt, nm, ret, __VA_ARGS__)
C(__iob_func, void *, void) { return g_iob; }
C(__acrt_iob_func, void *, uint32_t i) { return g_iob[i]; }
C(vfprintf, int, void *f, const char *s, mva ap) { return vfpr(f, s, ap); }
C(fprintf, int, void *f, const char *s, ...) { mva a; __builtin_ms_va_start(a, s); int n = vfpr(f, s, a); __builtin_ms_va_end(a); return n; }
C(printf, int, const char *s, ...) { mva a; __builtin_ms_va_start(a, s); int n = vfpr(g_iob[1], s, a); __builtin_ms_va_end(a); return n; }
C(sprintf, int, char *o, const char *s, ...) { mva a; __builtin_ms_va_start(a, s); int n = vfmt(o, 1u << 30, s, a); __builtin_ms_va_end(a); return n; }
C(__stdio_common_vsprintf, int, uint64_t opt, char *o, uint64_t cap, const char *s, void *loc, mva ap) { int n = vfmt(o, o ? cap : 0, s, ap); return (opt & 2) || (uint64_t)n < cap ? n : -1; }
C(__stdio_common_vsprintf_s, int, uint64_t opt, char *o, uint64_t cap, const char *s, void *loc, mva ap) { int n = vfmt(o, cap, s, ap); if ((uint64_t)n >= cap) { fprintf(stderr, "w64: vsprintf_s overflow\n"); abort(); } return n; }
C(__stdio_common_vfprintf, int, uint64_t opt, void *f, const char *s, void *loc, mva ap) { return vfpr(f, s, ap); }
C(fopen, void *, const char *p, const char *m) { return Fo(fopen(path(p), m)); }
C(freopen, void *, const char *p, const char *m, void *f) { return Fo(freopen(p ? path(p) : 0, m, F(f))); }
C(_fdopen, void *, int d, const char *m) { return Fo(fdopen(d, m)); }
C(fclose, int, void *f) { return fclose(F(f)); }
C(fread, uint64_t, void *p, uint64_t a, uint64_t b, void *f) { return fread(p, a, b, F(f)); }
C(fwrite, uint64_t, const void *p, uint64_t a, uint64_t b, void *f) { return fwrite(p, a, b, F(f)); }
C(fseek, int, void *f, int32_t o, int w) { return fseek(F(f), o, w); }
C(_fseeki64, int, void *f, int64_t o, int w) { return fseeko(F(f), o, w); }
C(_ftelli64, int64_t, void *f) { return ftello(F(f)); }
C(ftell, int32_t, void *f) { return (int32_t)ftell(F(f)); }
C(fgetpos, int, void *f, int64_t *p) { *p = ftello(F(f)); return *p < 0; }
C(fsetpos, int, void *f, const int64_t *p) { return fseeko(F(f), *p, 0); }
C(feof, int, void *f) { return feof(F(f)); }
C(ferror, int, void *f) { return ferror(F(f)); }
C(clearerr, void, void *f) { clearerr(F(f)); }
C(fflush, int, void *f) { return fflush(f ? F(f) : 0); }
C(setvbuf, int, void *f, char *b, int m, uint64_t n) { return setvbuf(F(f), b, m == 0 ? _IOFBF : m == 4 ? _IONBF : _IOLBF, n); }
C(fgets, char *, char *b, int n, void *f) { return fgets(b, n, F(f)); }
C(fgetc, int, void *f) { return fgetc(F(f)); }
C(getc, int, void *f) { return getc(F(f)); }
C(getchar, int, void) { return getchar(); }
C(ungetc, int, int c, void *f) { return ungetc(c, F(f)); }
C(fputc, int, int c, void *f) { return fputc(c, F(f)); }
C(putc, int, int c, void *f) { return putc(c, F(f)); }
C(putchar, int, int c) { return putchar(c); }
C(fputs, int, const char *s, void *f) { return fputs(s, F(f)); }
C(puts, int, const char *s) { return puts(s); }
C(perror, void, const char *s) { perror(s); }
C(remove, int, const char *p) { return remove(path(p)); }
C(rename, int, const char *a, const char *b) { return rename(path(a), path(b)); }
C(_fileno, int, void *f) { return fileno(F(f)); }
C(_isatty, int, int d) { return isatty(d); }
C(_setmode, int, int d, int m) { return 0x8000; }
C(_get_osfhandle, int64_t, int d) { return d + 0x100; }
C(_open, int, const char *p, int fl, int mode) { int o = fl & 3; if (fl & 8) o |= O_APPEND; if (fl & 0x100) o |= O_CREAT; if (fl & 0x200) o |= O_TRUNC; if (fl & 0x400) o |= O_EXCL; return open(path(p), o, 0644); }
C(_close, int, int d) { return close(d); }
C(_read, int, int d, void *p, uint32_t n) { return (int)read(d, p, n); }
C(_write, int, int d, const void *p, uint32_t n) { return (int)write(d, p, n); }
C(_lseeki64, int64_t, int d, int64_t o, int w) { return lseek(d, o, w); }
C(_unlink, int, const char *p) { return unlink(path(p)); }
C(_chmod, int, const char *p, int m) { return chmod(path(p), m & 0200 ? 0644 : 0444); }
C(_mkdir, int, const char *p) { return mkdir(path(p), 0755); }
C(_commit, int, int d) { return fsync(d); }
C(_filelengthi64, int64_t, int d) { struct stat s; return fstat(d, &s) ? -1 : s.st_size; }
static void st(uint8_t *o, const struct stat *s) { memset(o, 0, 56); uint16_t m = (S_ISDIR(s->st_mode) ? 0x4000 : S_ISCHR(s->st_mode) ? 0x2000 : S_ISFIFO(s->st_mode) ? 0x1000 : 0x8000) | (s->st_mode & 0777); memcpy(o + 6, &m, 2); o[8] = 1; memcpy(o + 24, &s->st_size, 8); memcpy(o + 32, &s->st_atime, 8); memcpy(o + 40, &s->st_mtime, 8); memcpy(o + 48, &s->st_ctime, 8); }
C(_stat64, int, const char *p, uint8_t *o) { struct stat s; if (stat(path(p), &s)) return -1; st(o, &s); return 0; }
C(_fstat64, int, int d, uint8_t *o) { struct stat s; if (fstat(d, &s)) return -1; st(o, &s); return 0; }
C(_utime64, int, const char *p, const int64_t *t) { struct utimbuf u = {t ? t[0] : time(0), t ? t[1] : time(0)}; return utime(path(p), &u); }
C(__getmainargs, int, int *c, char ***v, char ***e, int g, void *s) { extern char **environ; *c = w64_argc; *v = w64_argv; *e = environ; return 0; }
static char **g_env0; static int g_fm = 0x8000, g_cm;
W64ADDR(msvcrt, __initenv, &g_env0)
W64ADDR(msvcrt, _fmode, &g_fm)
W64ADDR(msvcrt, _commode, &g_cm)
C(__set_app_type, void, int t) {}
C(__setusermatherr, void, void *f) {}
C(_amsg_exit, void, int n) { fprintf(stderr, "w64: runtime error %d\n", n); exit(255); }
static WINAPI64 void (*g_ax[64])(void); static int g_nax;
static void run_ax(void) { while (g_nax) g_ax[--g_nax](); }
C(atexit, int, WINAPI64 void (*f)(void)) { if (g_nax == 64) return -1; g_ax[g_nax++] = f; return 0; }
C(_cexit, void, void) { run_ax(); fflush(0); }
C(exit, void, int c) { run_ax(); exit(c); }
C(_exit, void, int c) { fflush(0); _exit(c); }
C(terminate, void, void) { fprintf(stderr, "w64: terminate()\n"); abort(); }
C(getenv, char *, const char *n) { return getenv(n); }
C(system, int, const char *s) { return s ? -1 : 0; }
C(signal, void *, int s, void *h) { return 0; }
C(_XcptFilter, int, uint32_t c, void *p) { return 0; }
C(qsort, void, void *b, uint64_t n, uint64_t w, WINAPI64 int (*f)(const void *, const void *)) {
    qsort_b(b, n, w, ^int(const void *x, const void *y) { return f(x, y); }); }
C(localeconv, void *, void) { return localeconv(); }
C(setlocale, char *, int c, const char *l) { static char r[] = "C"; return !l || !*l || !strcmp(l, "C") ? r : 0; }
C(___lc_codepage_func, uint32_t, void) { return 65001; }
C(___mb_cur_max_func, int, void) { return 1; }
C(clock, int32_t, void) { return (int32_t)(clock() / 1000); }
C(difftime64, double, int64_t a, int64_t b) { return (double)(a - b); }
C(_gmtime64, void *, const int64_t *t) { time_t v = *t; return gmtime(&v); }
C(_localtime64, void *, const int64_t *t) { time_t v = *t; return localtime(&v); }
C(_mktime64, int64_t, struct tm *t) { struct tm k = {0}; memcpy(&k, t, 36); int64_t r = mktime(&k); memcpy(t, &k, 36); return r; }
C(strftime, uint64_t, char *o, uint64_t n, const char *f, const struct tm *t) { struct tm k = {0}; memcpy(&k, t, 36); return strftime(o, n, f, &k); }
C(strerror, char *, int e) { return strerror(e); }
C(tmpnam, char *, char *b) { static char s[32]; char *o = b ? b : s; strcpy(o, "/tmp/w64XXXXXX"); int d = mkstemp(o); if (d >= 0) close(d); return o; }
C(_strdup, char *, const char *s) { return strdup(s); }
C(_stricmp, int, const char *a, const char *b) { return strcasecmp(a, b); }
C(strcpy_s, int, char *d, uint64_t n, const char *s) { if (strlen(s) >= n) { if (n) *d = 0; return 34; } strcpy(d, s); return 0; }
C(wcslen, uint64_t, const uint16_t *s) { uint64_t n = 0; while (s[n]) n++; return n; }
C(wcsncmp, int, const uint16_t *a, const uint16_t *b, uint64_t n) { for (; n; n--, a++, b++) { if (*a != *b) return *a < *b ? -1 : 1; if (!*a) break; } return 0; }
C(iswctype, int, uint16_t c, int t) { return t & 1 ? c < 128 && isupper(c) : t & 2 ? c < 128 && islower(c) : t & 4 ? c < 128 && isdigit(c) : t & 8 ? c < 128 && isspace(c) : 0; }
#define S1(nm, ret, T) C(nm, ret, T a) { return nm(a); }
S1(isalnum, int, int) S1(isalpha, int, int) S1(iscntrl, int, int) S1(isgraph, int, int) S1(islower, int, int) S1(ispunct, int, int) S1(isspace, int, int) S1(isupper, int, int) S1(isxdigit, int, int) S1(tolower, int, int) S1(toupper, int, int) S1(isdigit, int, int)
S1(acos, double, double) S1(asin, double, double) S1(atan, double, double) S1(tan, double, double) S1(sin, double, double) S1(cos, double, double) S1(exp, double, double) S1(log, double, double) S1(log10, double, double) S1(sqrt, double, double) S1(floor, double, double) S1(ceil, double, double)
S1(sinf, float, float) S1(cosf, float, float) S1(tanf, float, float) S1(sqrtf, float, float) S1(expf, float, float) S1(logf, float, float)
S1(atol, int32_t, const char *) S1(atoi, int, const char *) S1(atof, double, const char *)
C(pow, double, double a, double b) { return pow(a, b); }
C(fmod, double, double a, double b) { return fmod(a, b); }
C(atan2, double, double a, double b) { return atan2(a, b); }
C(memcmp, int, const void *a, const void *b, uint64_t n) { return memcmp(a, b, n); }
C(strcpy, char *, char *a, const char *b) { return strcpy(a, b); }
C(strcoll, int, const char *a, const char *b) { return strcoll(a, b); }
C(strncmp, int, const char *a, const char *b, uint64_t n) { return strncmp(a, b, n); }
C(strchr, char *, const char *a, int c) { return strchr(a, c); }
C(strrchr, char *, const char *a, int c) { return strrchr(a, c); }
C(strstr, char *, const char *a, const char *b) { return strstr(a, b); }
C(strpbrk, char *, const char *a, const char *b) { return strpbrk(a, b); }
C(strspn, uint64_t, const char *a, const char *b) { return strspn(a, b); }
C(strcspn, uint64_t, const char *a, const char *b) { return strcspn(a, b); }
C(_beginthreadex, uint64_t, void *sa, uint32_t stk, WINAPI64 uint32_t (*f)(void *), void *arg, uint32_t fl, uint32_t *id) { uint64_t w64_thread(void *, void *, uint32_t *, uint64_t); return w64_thread((void *)f, arg, id, stk); }
/* second group: what Microsoft's shader compiler and typical MSVC programs add */
#include <xlocale.h>
#include <wchar.h>
C(sprintf_s, int, char *o, uint64_t n, const char *s, ...) { mva a; __builtin_ms_va_start(a, s); int r = vfmt(o, n, s, a); __builtin_ms_va_end(a); return (uint64_t)r < n ? r : -1; }
C(vsprintf_s, int, char *o, uint64_t n, const char *s, mva a) { int r = vfmt(o, n, s, a); return (uint64_t)r < n ? r : -1; }
C(_vsnprintf, int, char *o, uint64_t n, const char *s, mva a) { char *t; mva b; __builtin_ms_va_copy(b, a); int r = vfmt(0, 0, s, b); t = malloc(r + 1); vfmt(t, r + 1, s, a); if (o) memcpy(o, t, (uint64_t)r + 1 <= n ? (uint64_t)r + 1 : n); free(t); return (uint64_t)r <= n ? r : -1; }
static int vwfmt(uint16_t *o, uint64_t n, const uint16_t *f, mva a) {   /* in a wide format a bare %s is wide */
    size_t L = 0; while (f[L]) L++; char *g = malloc(2 * L + 1); size_t k = 0;
    for (size_t i = 0; i < L; i++) { if (f[i] == '%') { g[k++] = '%'; size_t j = i + 1; while (j < L && strchr("-+ #0123456789.*", (char)f[j]) && f[j] < 128) g[k++] = (char)f[j++]; if (j < L && f[j] == '%') g[k++] = '%'; else if (j < L) { if (f[j] == 's') g[k++] = 'l'; g[k++] = (char)f[j]; } i = j; } else g[k++] = (char)f[i]; }
    g[k] = 0; mva b; __builtin_ms_va_copy(b, a); int r = vfmt(0, 0, g, b); char *out = malloc((size_t)r + 1); vfmt(out, (size_t)r + 1, g, a); free(g);
    uint64_t i = 0; for (; i < (uint64_t)r && i + 1 < n; i++) o[i] = (uint8_t)out[i];
    if (n) o[i] = 0;
    free(out); return (uint64_t)r < n ? r : -1; }
C(swprintf_s, int, uint16_t *o, uint64_t n, const uint16_t *f, ...) { mva a; __builtin_ms_va_start(a, f); int r = vwfmt(o, n, f, a); __builtin_ms_va_end(a); return r; }
C(_vsnwprintf, int, uint16_t *o, uint64_t n, const uint16_t *f, mva a) { return vwfmt(o, n, f, a); }
C(_snwprintf_s, int, uint16_t *o, uint64_t n, uint64_t c, const uint16_t *f, ...) { mva a; __builtin_ms_va_start(a, f); int r = vwfmt(o, n, f, a); __builtin_ms_va_end(a); return r; }
C(sscanf, int, const char *s, const char *f, ...) { mva a; __builtin_ms_va_start(a, f); void *p[10]; for (int i = 0; i < 10; i++) p[i] = __builtin_va_arg(a, void *); __builtin_ms_va_end(a);
    char g[512]; int k = 0, ns = 0;   /* Windows l on an integer is 32-bit: drop it, whatever flags or width precede it */
    for (int i = 0; f[i] && k < 500; i++) {
        g[k++] = f[i]; if (f[i] != '%') continue;
        i++; int star = 0; while (f[i] == '*' || isdigit((uint8_t)f[i])) { star |= f[i] == '*'; if (k < 500) g[k++] = f[i]; i++; }
        if (f[i] == 'l' && f[i + 1] && strchr("diuxXon", f[i + 1])) i++;
        if (f[i] == 'S' || f[i] == 'C' || ((f[i] == 'l' || f[i] == 'w') && f[i + 1] && strchr("sc[", f[i + 1]))) { fprintf(stderr, "w64: sscanf wide string not handled\n"); abort(); }   /* 2-byte on Windows, 4-byte here */
        if (!f[i]) break;
        ns += f[i] != '%' && !star; if (k < 500) g[k++] = f[i];
    }
    g[k] = 0; if (ns > 10) { fprintf(stderr, "w64: sscanf with more than 10 values not handled\n"); abort(); }
    return sscanf(s, g, p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[7], p[8], p[9]); }
C(strcat_s, int, char *d, uint64_t n, const char *s) { if (strlen(d) + strlen(s) >= n) { *d = 0; return 34; } strcat(d, s); return 0; }
C(strncpy_s, int, char *d, uint64_t n, const char *s, uint64_t c) { uint64_t l = strnlen(s, c == ~0ull ? n - 1 : c); if (l >= n) { *d = 0; return 34; } memcpy(d, s, l); d[l] = 0; return 0; }
C(memcpy_s, int, void *d, uint64_t n, const void *s, uint64_t c) { if (c > n) return 34; memcpy(d, s, c); return 0; }
C(strnlen, uint64_t, const char *s, uint64_t n) { return strnlen(s, n); }
C(strtoul, uint32_t, const char *s, char **e, int b) { return (uint32_t)strtoul(s, e, b); }
C(strtol, int32_t, const char *s, char **e, int b) { return (int32_t)strtol(s, e, b); }
C(_strtoui64, uint64_t, const char *s, char **e, int b) { return strtoull(s, e, b); }
C(strtod, double, const char *s, char **e) { return strtod(s, e); }
C(_strnicmp, int, const char *a, const char *b, uint64_t n) { return strncasecmp(a, b, n); }
C(_memicmp, int, const uint8_t *a, const uint8_t *b, uint64_t n) { for (; n; n--, a++, b++) if (tolower(*a) != tolower(*b)) return tolower(*a) - tolower(*b); return 0; }
C(_mbscmp, int, const char *a, const char *b) { return strcmp(a, b); }
C(_mbstrlen, uint64_t, const char *s) { return strlen(s); }
C(bsearch, void *, const void *k, const void *b, uint64_t n, uint64_t w, WINAPI64 int (*f)(const void *, const void *)) { uint64_t lo = 0, hi = n; while (lo < hi) { uint64_t m = (lo + hi) / 2; const char *p = (const char *)b + m * w; int c = f(k, p); if (!c) return (void *)p; if (c < 0) hi = m; else lo = m + 1; } return 0; }
C(wcschr, const uint16_t *, const uint16_t *s, uint16_t c) { for (;; s++) { if (*s == c) return s; if (!*s) return 0; } }
C(wcsrchr, const uint16_t *, const uint16_t *s, uint16_t c) { const uint16_t *r = 0; for (;; s++) { if (*s == c) r = s; if (!*s) return r; } }
C(wcscpy_s, int, uint16_t *d, uint64_t n, const uint16_t *s) { uint64_t i = 0; for (; i < n; i++) if (!(d[i] = s[i])) return 0; if (n) *d = 0; return 34; }
C(wcscat_s, int, uint16_t *d, uint64_t n, const uint16_t *s) { uint64_t k = 0; while (k < n && d[k]) k++; for (; k < n; k++) if (!(d[k] = *s++)) return 0; if (n) *d = 0; return 34; }
C(wcsncpy_s, int, uint16_t *d, uint64_t n, const uint16_t *s, uint64_t c) { uint64_t i = 0; for (; i < n && i < c && s[i]; i++) d[i] = s[i]; if (i >= n) { *d = 0; return 34; } d[i] = 0; return 0; }
C(_wcsicmp, int, const uint16_t *a, const uint16_t *b) { for (;; a++, b++) { int x = *a < 128 ? tolower(*a) : *a, y = *b < 128 ? tolower(*b) : *b; if (x != y) return x - y; if (!x) return 0; } }
C(_wcsnicmp, int, const uint16_t *a, const uint16_t *b, uint64_t n) { for (; n; n--, a++, b++) { int x = *a < 128 ? tolower(*a) : *a, y = *b < 128 ? tolower(*b) : *b; if (x != y) return x - y; if (!x) return 0; } return 0; }
C(_wcsdup, uint16_t *, const uint16_t *s) { uint64_t n = 0; while (s[n]) n++; uint16_t *o = malloc(n * 2 + 2); memcpy(o, s, n * 2 + 2); return o; }
C(towlower, uint16_t, uint16_t c) { return c < 128 ? tolower(c) : c; }
C(iswdigit, int, uint16_t c) { return c >= '0' && c <= '9'; }
C(_finite, int, double x) { return isfinite(x); }
C(_isnan, int, double x) { return isnan(x); }
C(_fpclass, int, double x) { int s = signbit(x) != 0; switch (fpclassify(x)) { case FP_NAN: return 2; case FP_INFINITE: return s ? 4 : 0x200; case FP_ZERO: return s ? 0x20 : 0x40; case FP_SUBNORMAL: return s ? 0x10 : 0x80; default: return s ? 8 : 0x100; } }
C(_clearfp, uint32_t, void) { uint32_t m; __asm__("stmxcsr %0" : "=m"(m)); uint32_t o = m & 63; m &= ~63u; __asm__("ldmxcsr %0" : : "m"(m)); return (o & 1 ? 0x10 : 0) | (o & 4 ? 8 : 0) | (o & 8 ? 4 : 0) | (o & 16 ? 2 : 0) | (o & 32 ? 1 : 0); }
/* masks only: every float exception is masked on macOS and stays so; rounding is refused loudly */
C(_controlfp, uint32_t, uint32_t v, uint32_t m) { if ((m & 0x300) && (v & 0x300)) { fprintf(stderr, "w64: _controlfp rounding mode not handled\n"); abort(); } return 0x9001f; }
C(modf, double, double x, double *i) { return modf(x, i); }
S1(cosh, double, double) S1(sinh, double, double) S1(tanh, double, double) S1(floorf, float, float) S1(ceilf, float, float)
C(powf, float, float a, float b) { return powf(a, b); }
C(_onexit, void *, WINAPI64 int (*f)(void)) { if (g_nax < 64) g_ax[g_nax++] = (void *)f; return (void *)f; }
C(__dllonexit, void *, void *f, void *a, void *b) { if (g_nax < 64) g_ax[g_nax++] = f; return f; }
C(_purecall, int, void) { fprintf(stderr, "w64: pure virtual call\n"); abort(); }
static WINAPI64 void *op_new(uint64_t n) { void *p = malloc(n ? n : 1); if (!p) abort(); return p; }
static WINAPI64 void op_del(void *p) { free(p); }
static WINAPI64 void ti_dtor(void *p) {}
#define CXX(id, nm, f) __attribute__((used, section("__DATA,w64nat"))) static const w64_native r_cxx_##id = {"msvcrt.dll", nm, (void *)f};
CXX(1, "??2@YAPEAX_K@Z", op_new) CXX(2, "??_U@YAPEAX_K@Z", op_new) CXX(3, "??3@YAXPEAX@Z", op_del) CXX(4, "??_V@YAXPEAX@Z", op_del) CXX(5, "??1type_info@@UEAA@XZ", ti_dtor)
S1(abs, int, int) S1(exp2f, float, float) S1(log2f, float, float)
S1(fabs, double, double) S1(fabsf, float, float)
