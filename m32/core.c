/* Runtime for a rewritten 32-bit Mac program: binds what the program imports to native functions here, sets up its
   32-bit stack and starts it. The program's image is part of this binary at its original addresses (the build puts
   each original segment there); its rewritten code is linked in and described by the m32_mod records.
   Shares the call glue (runtime/glue.s) and the low-memory allocator (runtime/lowheap.c) with the Windows runtime. */
#include "m32.h"
#include <errno.h>
#include <mach-o/getsect.h>
#include <mach-o/ldsyms.h>
#include <mach-o/dyld.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

__thread uint8_t *pe2_teb;
uint32_t pe2_argbytes[8192];            /* all zero: every native here is called the C way (caller removes arguments) */
extern uint8_t pe2_native_tab[], pe2_missing_tab[];
extern uint64_t pe2_call_game(uint64_t newaddr, const uint32_t *args, uint32_t nargs, uint64_t stacktop, uint64_t table, uint64_t teb);

static const pe2_native *g_nat; static uint32_t g_nnat;
static const char *g_missing[4096]; static uint32_t g_nmissing;

void m32_fatal(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt); fprintf(stderr, "m32: "); vfprintf(stderr, fmt, ap); fprintf(stderr, "\n"); va_end(ap); _exit(70);
}
uint64_t pe2_dispatch(uint32_t idx, uint32_t *args) {
    if (getenv("M32_TRACE")) fprintf(stderr, "m32: %s(%#x, %#x, %#x)\n", g_nat[idx].name, args[0], args[1], args[2]);
    return g_nat[idx].fn(args);
}
void pe2_missing_c(uint32_t idx) { m32_fatal("the program called %s, which is not implemented", idx < g_nmissing ? g_missing[idx] : "?"); }
void m32_bad_target(uint32_t a) { m32_fatal("jump to %#x, which is not code this program was rewritten with", a); }

/* a function the program imports: the address of its entry stub (below 4 GB, so it fits a 32-bit pointer slot) */
static uint32_t native_addr(const char *sym) {
    char n[128]; snprintf(n, sizeof n, "%s", sym[0] == '_' ? sym + 1 : sym);
    char *v = strchr(n, '$'); if (v) *v = 0;                 /* name$UNIX2003 and the like: a variant of the same function */
    for (uint32_t i = 0; i < g_nnat; i++) if (!strcmp(g_nat[i].name, n)) return A32(pe2_native_tab + 16 * i);
    if (g_nmissing >= 4096) m32_fatal("too many missing imports");
    g_missing[g_nmissing] = sym; return A32(pe2_missing_tab + 16 * g_nmissing++);
}

/* ---- data the program imports by name: each is a variable in low memory ---- */
static struct { const char *name; uint32_t addr; } g_data[64]; static int g_ndata;
uint32_t m32_data(const char *name, uint32_t size) {
    for (int i = 0; i < g_ndata; i++) if (!strcmp(g_data[i].name, name)) return g_data[i].addr;
    if (g_ndata >= 64) m32_fatal("too many data imports");
    g_data[g_ndata].name = name; g_data[g_ndata].addr = A32(lo_alloc(size < 16 ? 16 : size, 1)); return g_data[g_ndata++].addr;
}
static int is_data(const char *s) {
    static const char *const names[] = {"___stderrp", "___stdoutp", "___stdinp", "_errno", "__DefaultRuneLocale", "_NSApp", "_environ",
        "___stack_chk_guard", "__cthread_init_routine", "_mach_init_routine", "___keymgr_dwarf2_register_sections", "dyld_stub_binder", 0};
    for (int i = 0; names[i]; i++) if (!strcmp(s, names[i])) return 1;
    return 0;
}

uint64_t m32_code(uint32_t orig) {
    for (const m32_mod *const *m = m32_modules; *m; m++)
        if (orig >= (*m)->lo && orig < (*m)->hi) { uint32_t n = (*m)->map[orig - (*m)->lo]; if (n) return (uint64_t)(uintptr_t)((*m)->text0 + n); }
    if (orig >= 0xa0000000u) return orig;          /* already native: an entry stub */
    m32_bad_target(orig); return 0;
}
/* call program code from native code (a callback), on the calling thread's own program stack */
uint64_t m32_call(uint32_t orig, const uint32_t *args, uint32_t n) {
    uint32_t top = (*teb32(TEB_STACKTOP) - 64) & ~15u;
    static __thread uint32_t depth_sp; uint32_t save = depth_sp;
    if (depth_sp) top = (depth_sp - 256) & ~15u;                    /* nested: below the frame that called out */
    top -= (16 - (4 * n) % 16) % 16;                                /* the stack is 16-byte aligned where the arguments end */
    depth_sp = top - 4 * n - 4;
    uint64_t r = pe2_call_game(m32_code(orig), args, n, top, 0, (uint64_t)(uintptr_t)pe2_teb);
    depth_sp = save; return r;
}
uint8_t *m32_new_thread_block(uint32_t stack_size) {
    uint32_t stack = pages_alloc(stack_size), teb = pages_alloc(TEB_SIZE);
    if (!stack || !teb) m32_fatal("out of low memory for a thread");
    uint32_t *t = P(teb); t[TEB_STACKTOP / 4] = stack + stack_size; t[TEB_STACKLIM / 4] = stack; t[TEB_SELF / 4] = teb;
    return P(teb);
}

int main(int argc, char **argv) {
    unsigned long sz = 0; g_nat = (const pe2_native *)getsectiondata(&_mh_execute_header, "__DATA", "pe2nat", &sz); g_nnat = (uint32_t)(sz / sizeof *g_nat);
    if (g_nnat > 8192) m32_fatal("too many natives");
    pe2_teb = m32_new_thread_block(8u << 20);
    m32_libc_init();
    for (const m32_mod *const *mp = m32_modules; *mp; mp++) {
        const m32_mod *m = *mp;
        for (uint64_t i = 0; i < m->nstubs; i++) *m->stubs[i].slot = is_data(m->stubs[i].name) ? 0 : native_addr(m->stubs[i].name);
        for (uint64_t i = 0; i < m->nslots; i++) {
            const char *n = m->slots[i].name;
            *(uint32_t *)P(m->slots[i].addr) = is_data(n) ? m32_data(n, 16) : native_addr(n);
        }
    }
    if (g_nmissing && getenv("M32_TRACE")) for (uint32_t i = 0; i < g_nmissing; i++) fprintf(stderr, "m32: not implemented: %s\n", g_missing[i]);
    /* the program's files are in "data" next to the app; it starts there */
    char p[4096], real[4096]; uint32_t n = sizeof p;
    if (!getenv("M32_ROOT") && !_NSGetExecutablePath(p, &n) && realpath(p, real)) {
        char *a = strstr(real, ".app/Contents/MacOS/");
        /* an installed app names the folder that holds its files in Contents/Resources/daisy-root */
        char rf[4200], line[4096] = ""; FILE *rfp = 0;
        if (a) { snprintf(rf, sizeof rf, "%.*s.app/Contents/Resources/daisy-root", (int)(a - real), real); rfp = fopen(rf, "r"); }
        if (rfp) { if (!fgets(line, sizeof line - 8, rfp)) line[0] = 0; fclose(rfp); line[strcspn(line, "\n")] = 0; }
        if (line[0]) { strcat(line, "/data"); chdir(line); }
        else if (a) { *a = 0; char *s = strrchr(real, '/'); if (s) { strcpy(s, "/data"); chdir(real); } }
    } else if (getenv("M32_ROOT")) chdir(getenv("M32_ROOT"));
    /* its main(argc, argv): argv is an array of 32-bit pointers in low memory */
    uint32_t *av = lo_alloc(4 * (argc + 1), 1);
    for (int i = 0; i < argc; i++) av[i] = A32(lo_strdup(argv[i]));
    uint32_t args[2] = {(uint32_t)argc, A32(av)};
    if (!m32_main) m32_fatal("the program's main function was not found");
    uint64_t r = m32_call(m32_main, args, 2);
    fflush(0); return (int)r;
}
