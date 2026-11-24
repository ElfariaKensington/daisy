#include "../../w64/w64.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <mach-o/dyld.h>
extern const w64_mod *const app_mods[];
int main(int argc, char **argv) {
    /* a bundled app finds the program's files in the data folder next to it */
    char p[2048]; uint32_t n = sizeof p; char *a; if (!getenv("W64_ROOT") && !_NSGetExecutablePath(p, &n) && (a = strstr(p, ".app/Contents/MacOS/"))) { *a = 0; char *s = strrchr(p, '/'); if (s) { strcpy(s, "/data"); setenv("W64_ROOT", p, 1); } }
    w64_init(); int i = 0; for (; app_mods[i + 1]; i++) if (w64_load(app_mods[i])) return 1; int r = w64_run(app_mods[i], argc, argv); fflush(0); return r; }
