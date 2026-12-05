/*
 * Refined Chess - command line tool
 *
 *   refined-cli perft                         move-generation test suite
 *   refined-cli bench [ms]                    search speed and tactics
 *   refined-cli selfplay [games] [A] [B] [ms] engine vs engine, levels 1..7
 *   refined-cli                               UCI mode (for any UCI chess GUI)
 */
#include "cli.h"
#include "levels.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int arg_int(int argc, char **argv, int i, int def) {
    return argc > i ? atoi(argv[i]) : def;
}

int main(int argc, char **argv) {
    engine_init();
    const char *cmd = argc >= 2 ? argv[1] : "";

    if (!strcmp(cmd, "perft")) return run_perft_suite();
    if (!strcmp(cmd, "bench")) return run_bench(arg_int(argc, argv, 2, 3000));
    if (!strcmp(cmd, "selfplay")) {
        int games = arg_int(argc, argv, 2, 2);
        int a = arg_int(argc, argv, 3, DEFAULT_LEVEL + 1);
        int b = arg_int(argc, argv, 4, DEFAULT_LEVEL + 1);
        int ms = arg_int(argc, argv, 5, 0);
        if (a < 1 || a > NUM_LEVELS || b < 1 || b > NUM_LEVELS) {
            printf("levels must be 1..%d\n", NUM_LEVELS);
            return 1;
        }
        return run_selfplay(games, a, b, ms);
    }
    if (cmd[0] && strcmp(cmd, "uci")) {
        printf("usage: refined-cli [perft | bench [ms] | selfplay [games] [levelA] [levelB] [ms]]\n"
               "       with no arguments it runs as a UCI engine\n");
        return 1;
    }
    return run_uci();
}
