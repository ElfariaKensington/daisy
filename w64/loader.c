#include "w64.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <pthread.h>
#include <mach-o/getsect.h>
#include <mach-o/dyld.h>
#include <sys/mman.h>
#include <unistd.h>

static pthread_key_t g_key;
static uint32_t g_tls_count = 1;   /* slot 0 belongs to the program itself: its code may assume that */
static struct { const uint8_t *start; uint64_t len, zero; } g_tls[64];
static const w64_mod *g_mods[64]; static int g_nmods;
#define AT(m, rva, T) ((T *)(uintptr_t)((m)->base + (rva)))
uint8_t *w64_teb(void) { return pthread_getspecific(g_key); }

static uint8_t w64_peb[0x1000];
void w64_thread_attach(void) {
    if (w64_teb()) return;
    uint8_t *t = calloc(1, 0x2000), *sp = pthread_get_stackaddr_np(pthread_self());
    *(uint64_t *)(t + 0x08) = (uint64_t)sp;
    *(uint64_t *)(t + 0x10) = (uint64_t)sp - pthread_get_stacksize_np(pthread_self());
    *(uint64_t *)(t + 0x30) = (uint64_t)t;
    uint64_t tid; pthread_threadid_np(0, &tid);
    *(uint64_t *)(t + 0x40) = getpid(); *(uint64_t *)(t + 0x48) = tid;
    /* process block: image base, start-up parameters; no debugger, no heap flags */
    static uint8_t par[0x600]; uint8_t *peb = w64_peb; *(void **)(peb + 0x20) = par; par[8] = 1; extern const w64_mod *w64_main; if (w64_main) *(uint64_t *)(peb + 0x10) = w64_main->base; *(void **)(t + 0x60) = peb;
    void **arr = calloc(64, 8); *(void ***)(t + 0x58) = arr;
    for (uint32_t i = 0; i < g_tls_count; i++) { arr[i] = calloc(1, g_tls[i].len + g_tls[i].zero + 16); memcpy(arr[i], g_tls[i].start, g_tls[i].len); }
    pthread_setspecific(g_key, t); w64_seh_thread();
}
void w64_init(void) {
    if (pthread_key_create(&g_key, 0)) abort();
    w64_thread_attach(); w64_seh_init();
    /* the thunks read gs:[key*8]: prove that is where this macOS keeps the slot before any Windows code runs */
    uint64_t v; __asm__("movq %%gs:(%1), %0" : "=r"(v) : "r"((uint64_t)g_key * 8));
    if (v != (uint64_t)w64_teb()) { fprintf(stderr, "w64: thread slot is not at gs:[key*8]\n"); abort(); }
}
static void *find_native(const char *dll, const char *fn) {
    if (!fn) return 0;
    unsigned long n; const w64_native *r = (void *)getsectiondata((void *)_dyld_get_image_header(0), "__DATA", "w64nat", &n);
    /* the api-ms-* names and ntdll are doors to the same functions */
    int crt = !strncasecmp(dll, "api-ms-win-crt-", 15) || !strcasecmp(dll, "ucrtbase.dll");
    if (!strcasecmp(dll, "libgcc_s_seh-1.dll")) dll = "libgcc_s_seh_1.dll"; if (!strcasecmp(dll, "dxgi.dll") || 0) {}
    const char *want = crt ? "msvcrt.dll" : !strncasecmp(dll, "api-ms-win-", 11) || !strcasecmp(dll, "ntdll.dll") || !strcasecmp(dll, "kernelbase.dll") ? "KERNEL32.dll" : dll;
    const char *w64_ws_ord(int); if (fn[0] == '#' && (!strcasecmp(want, "ws2_32.dll") || !strcasecmp(want, "wsock32.dll"))) { const char *q = w64_ws_ord(atoi(fn + 1)); if (q) fn = q; }
    const char *w64_ole_ord(int); if (fn[0] == '#' && !strcasecmp(want, "oleaut32.dll")) { const char *q = w64_ole_ord(atoi(fn + 1)); if (q) fn = q; }
    if (!strcasecmp(want, "shfolder.dll")) want = "shell32.dll"; if (!strcasecmp(want, "security.dll")) want = "secur32.dll";
    char dash[96]; snprintf(dash, 96, "%s", want); for (char *q = dash; *q; q++) if (*q == '-') *q = '_'; want = dash;
    for (unsigned long i = 0; i < n / sizeof *r; i++) if (!strcasecmp(r[i].dll, want) && !strcmp(r[i].name, fn)) return r[i].fn;
    if (!strcasecmp(want, "ws2_32.dll")) return find_native("wsock32.dll", fn);
    return 0;
}
void *w64_export(const w64_mod *m, const char *name) {
    uint32_t *nt = AT(m, *AT(m, 0x3c, uint32_t), uint32_t), *d = AT(m, nt[(24 + 112) / 4], uint32_t);
    if (!nt[(24 + 112) / 4]) return 0;
    uint32_t *fn = AT(m, d[7], uint32_t), *nm = AT(m, d[8], uint32_t); uint16_t *od = AT(m, d[9], uint16_t);
    for (uint32_t i = 0; i < d[6]; i++) if (!strcmp(AT(m, nm[i], char), name)) {
        uint32_t r = fn[od[i]], dr = nt[(24 + 112) / 4], dn = nt[(24 + 116) / 4]; if (r - dr >= dn) return AT(m, r, void);
        char b[256]; snprintf(b, sizeof b, "%s", AT(m, r, char)); char *q = strrchr(b, '.'); if (!q) return 0; *q = 0; char d[270]; snprintf(d, sizeof d, "%s.dll", b);   /* the name lives in another library */
        for (int k = 0; k < g_nmods; k++) if (g_mods[k] != m && !strcasecmp(g_mods[k]->name, d)) return w64_export(g_mods[k], q + 1);
        return find_native(d, q + 1); }
    return 0;
}
/* a missing function stops with its name when it is called, never silently; the stubs are part of the binary (seh.s) */
static const char *g_miss[4096]; static int g_nmiss; extern uint8_t w64_missing_tab[];
void w64_missing(uint32_t i) { fprintf(stderr, "w64: MISSING %s called\n", g_miss[i]); fflush(stderr); if (!getenv("W64_SOFT")) _exit(70); /* W64_SOFT: discovery runs only, answers 0 */ }
static void *missing_stub(const char *what) { if (g_nmiss == 4096) { fprintf(stderr, "w64: too many missing functions\n"); abort(); } g_miss[g_nmiss] = what; return w64_missing_tab + 16 * g_nmiss++; }
int w64_load(const w64_mod *m) {
    uint32_t *nt = AT(m, *AT(m, 0x3c, uint32_t), uint32_t), imp = nt[(24 + 112 + 8) / 4], tls = nt[(24 + 112 + 72) / 4], miss = 0, n = 0;
    if (nt[0] != 0x4550) { fprintf(stderr, "w64: %s is not mapped at %#llx\n", m->name, m->base); return 1; }
    *(uint64_t *)m->slot = (uint64_t)g_key * 8;
    for (uint32_t *d = AT(m, imp, uint32_t); imp && d[3]; d += 5) {
        const char *dll = AT(m, d[3], char); uint64_t *t = AT(m, d[0] ? d[0] : d[4], uint64_t), *iat = AT(m, d[4], uint64_t);
        const w64_mod *from = 0; for (int i = 0; i < g_nmods; i++) if (!strcasecmp(g_mods[i]->name, dll)) from = g_mods[i];
        for (; *t; t++, iat++, n++) {
            char ord[16]; const char *fn = ord; if (*t >> 63) snprintf(ord, 16, "#%d", (int)(*t & 0xffff)); else fn = AT(m, (uint32_t)*t + 2, char);
            void *f = from ? w64_export(from, fn) : find_native(dll, fn);
            for (int i = 0; !f && !from && i < g_nmods; i++) if (!strncasecmp(g_mods[i]->name, "vcruntime", 9)) f = w64_export(g_mods[i], fn);
            if (!f && !from && !strcmp(fn, "__CxxFrameHandler")) for (int i = 0; !f && i < g_nmods; i++) f = w64_export(g_mods[i], "__CxxFrameHandler3");
            if (!f) { char *w; asprintf(&w, "%s!%s", dll, fn); f = missing_stub(w); miss++; if (getenv("W64_MISSING")) fprintf(stderr, "w64: missing %s\n", w); }
            *iat = (uint64_t)f;
        }
    }
    uint64_t *td = tls ? AT(m, tls, uint64_t) : 0;
    if (td && g_tls_count < 64) {
        extern const w64_mod *w64_main; uint32_t i = m == w64_main ? 0 : g_tls_count++; g_tls[i].start = (void *)td[0]; g_tls[i].len = td[1] - td[0]; g_tls[i].zero = (uint32_t)td[4];
        *(uint32_t *)td[2] = i;
        void **arr = *(void ***)(w64_teb() + 0x58); arr[i] = calloc(1, g_tls[i].len + g_tls[i].zero + 16); memcpy(arr[i], g_tls[i].start, g_tls[i].len);
        for (uint64_t *cb = (uint64_t *)td[3]; cb && *cb; cb++) ((WINAPI64 void (*)(void *, uint32_t, void *))*cb)((void *)m->base, 1, 0);
    }
    g_mods[g_nmods++] = m;
    int dll = (nt[22 / 4] >> 16) & 0x2000, ok = 1;
    if (dll && m->entry) ok = ((WINAPI64 int (*)(void *, uint32_t, void *))(m->base + m->entry))((void *)m->base, 1, 0);
    fprintf(stderr, "w64: %s at %#llx, %u imports (%u missing), DllMain %s\n", m->name, m->base, n, miss, ok ? "ok" : "FAILED");
    return !ok;
}
/* A handle to one of our own (native) DLLs is the address of its name; a built module's handle is its base. */
void *w64_module(const char *name) {
    for (const char *q = name; *q; q++) if (*q == '\\' || *q == '/') name = q + 1; char b[256]; snprintf(b, sizeof b, "%s%s", name, strchr(name, '.') ? "" : ".dll"); if (b[0] && b[strlen(b) - 1] == '.') b[strlen(b) - 1] = 0;
    for (int i = 0; i < g_nmods; i++) if (!strcasecmp(g_mods[i]->name, b)) return (void *)g_mods[i]->base;
    unsigned long n; const w64_native *r = (void *)getsectiondata((void *)_dyld_get_image_header(0), "__DATA", "w64nat", &n);
    for (unsigned long i = 0; i < n / sizeof *r; i++) if (!strcasecmp(r[i].dll, b)) return (void *)r[i].dll;
    if (!strcasecmp(b, "security.dll")) return (void *)"secur32.dll"; if (!strcasecmp(b, "shfolder.dll")) return (void *)"shell32.dll";
    if (!strncasecmp(b, "api-ms-win-crt", 14) || !strcasecmp(b, "ucrtbase.dll")) return (void *)"msvcrt.dll";
    if (!strncasecmp(b, "api-ms-win-core", 15) || !strcasecmp(b, "ntdll.dll") || !strcasecmp(b, "kernelbase.dll")) return (void *)"KERNEL32.dll";
    if (getenv("W64_SOFT")) fprintf(stderr, "w64: no DLL %s\n", b);
    return 0;
}
void *w64_proc(void *h, const char *fn) {
    if (!h || (uint64_t)fn < 0x10000) return 0;
    for (int i = 0; i < g_nmods; i++) if ((void *)g_mods[i]->base == h) return w64_export(g_mods[i], fn);
    return find_native(h, fn);
}
const w64_mod *w64_mod_at(uint64_t a) { for (int i = 0; i < g_nmods; i++) if (a - g_mods[i]->base < g_mods[i]->size) return g_mods[i]; return 0; }
int w64_argc; char **w64_argv; const w64_mod *w64_main;
/* what a library may ask about the program while it loads */
void w64_prepare(const w64_mod *m, int argc, char **argv) { if (w64_main) return; w64_argc = argc; w64_argv = argv; w64_main = m; static char a0[300]; snprintf(a0, sizeof a0, "C:\\daisy\\%s", m->name); if (argc > 0) argv[0] = a0; *(uint64_t *)(w64_peb + 0x10) = m->base; if (getenv("W64_ROOT") && chdir(getenv("W64_ROOT"))) perror("W64_ROOT"); }
int w64_run(const w64_mod *m, int argc, char **argv) { w64_prepare(m, argc, argv); if (w64_load(m)) return 1; return ((WINAPI64 int (*)(void))(m->base + m->entry))(); }
void *w64_proc_or_missing(const char *dll, const char *name) { void *f = find_native(dll, name); if (f) return f; char *w; asprintf(&w, "%s!%s", dll, name); return missing_stub(w); }
void *w64_native_fn(const char *dll, const char *name) { return find_native(dll, name); }
