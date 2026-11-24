#include "../../w64/w64.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
extern const w64_mod vcrt_mod, eh_mod; static int fails;
static void *X(const char *n) { void *f = w64_export(&eh_mod, n); if (!f) { printf("no export %s\n", n); exit(71); } return f; }
static WINAPI64 int (*get)(int); static WINAPI64 void (*clr)(void);
static void run(const char *what, const char *fn, int arg, int want, const char *wlog) {
    clr(); int got = ((WINAPI64 int (*)(int))X(fn))(arg); char l[256] = ""; for (int i = 0; get(i) != -9999; i++) { char t[16]; snprintf(t, 16, "%s%d", i ? " " : "", get(i)); strcat(l, t); if (i > 30) break; }
    int ok = got == want && (!wlog || !strcmp(l, wlog)); fails += !ok; printf("%s  %s (got %d want %d%s%s)\n", ok ? "ok  " : "FAIL", what, got, want, wlog ? "; log " : "", wlog ? l : ""); }
int main(int argc, char **argv) {
    setvbuf(stdout, 0, _IONBF, 0); w64_init(); if (w64_load(&vcrt_mod) || w64_load(&eh_mod)) return 1;
    get = X("get"); clr = X("clr");
    if (argc > 1) { ((WINAPI64 void (*)(int))X("raw"))(1); puts("FAIL returned from an uncaught throw"); return 0; }
    run("bad pointer write caught by __except", "s_av", 0, 11, 0);
    run("divide by zero, filter reads the code", "s_div", 0, 12, 0);
    run("__finally runs before the outer __except", "s_fin", 0, 13, "1 2 3");
    run("RaiseException caught by its code", "s_raise", 0, 14, 0);
    run("filter says continue: execution resumes", "s_cont", 0, 15, "99");
    run("inner filter declines, outer takes it", "s_pass", 0, 16, 0);
    run("return out of __try runs __finally each time", "s_goto", 0, 17, "20 21");
    run("C++ throw int, destructors in order", "c_int", 0, 42, "7 1 -1 -7 100");
    run("catch a derived object by base reference", "c_base", 0, 29, 0);
    run("catch (...) takes a string", "c_all", 0, 2, 0);
    run("rethrow with a live local in the catch", "c_rethrow", 0, 15, "4 -4 50 -50");
    run("throw inside a catch handler", "c_nested", 0, 44, 0);
    run("catch replaced by a new throw", "c_replace", 0, 7, 0);
    run("3000 throws in a loop", "c_loop", 9000, 6000 + 3000 * 42, 0);
    clr(); int r = ((WINAPI64 int (*)(void *))X("c_cb"))(X("raw")); fails += r != 42; printf("%s  throw through a function pointer (got %d want 42)\n", r == 42 ? "ok  " : "FAIL", r);
    printf("%d failed\n", fails); return fails;
}
