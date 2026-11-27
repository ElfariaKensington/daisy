/* Program entry: map the game, set up its Windows view (command line, its folder as cwd), run its entry point. */
#include "pe2.h"
#include <stdio.h>
#include <stdlib.h>
extern const char *pe2_program_exe;            /* generated */
void pe2_set_cmdline(const char *exe_win, int argc, char **argv);
void pe2_set_cwd_win(const char *w);
int main(int argc, char **argv) {
    pe2_init(argc, argv);
    char exe_win[300]; snprintf(exe_win, sizeof exe_win, "%s\\%s", pe2_gamedir_win, pe2_program_exe);
    pe2_set_cmdline(exe_win, argc - 1, argv + 1);
    pe2_set_cwd_win(pe2_gamedir_win);
    pe2_run(pe2_program_exe);
    return 0;
}
