#include "../../w64/w64.h"
#include <stdio.h>
extern const w64_mod *const app_mods[];
int main(int argc, char **argv) { w64_init(); int i = 0; for (; app_mods[i + 1]; i++) if (w64_load(app_mods[i])) return 1; int r = w64_run(app_mods[i], argc, argv); fflush(0); return r; }
