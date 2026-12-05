/*
 * Benchmark (search speed + tactical positions) and engine-vs-engine self-play.
 */
#include "cli.h"
#include "levels.h"

#include <stdio.h>
#include <string.h>

static Position pos;   /* large: kept off the stack */

/* ====================================================================== */
/*  Benchmark                                                             */
/* ====================================================================== */

static const char *const BENCH_FENS[] = {
    START_FEN,
    "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
    "r1bqkb1r/pppp1ppp/2n2n2/4p2Q/2B1P3/8/PPPP1PPP/RNB1K1NR w KQkq - 4 4",       /* Qxf7# */
    "2rr3k/pp3pp1/1nnqbN1p/3pN3/2pP4/2P3Q1/PPB4P/R4RK1 w - - 0 1",              /* WAC.001 Qg6 */
    "r1b1kb1r/pppp1ppp/5q2/4n3/3KP3/2N3PN/PPP4P/R1BQ1B1R b kq - 0 1",          /* WAC.003 Bc5+ */
    "5rk1/1ppb3p/p1pb4/6q1/3P1p1r/2P1R2P/PP1BQ1P1/5RKN w - - 0 1",              /* WAC.005 Rg3 */
    "r1bq2rk/pp3pbp/2p1p1pQ/7P/3P4/2PB1N2/PP3PPR/2KR4 w - - 0 1",              /* WAC.004 Qxh7+ */
    "8/8/8/8/8/2k5/8/3K1Q2 w - - 0 1",                                          /* KQK */
    "8/8/8/4k3/8/8/8/R3K3 w - - 0 1",                                            /* KRK */
    "6k1/5ppp/8/8/8/8/5PPP/3R2K1 w - - 0 1",                                     /* back rank */
};

int run_bench(int time_ms) {
    SearchLimits lim;
    memset(&lim, 0, sizeof(lim));
    lim.time_ms = time_ms;
    lim.on_iter = print_uci_info;

    U64 total = 0;
    int64_t t0 = now_ms();
    for (int i = 0; i < (int)(sizeof(BENCH_FENS) / sizeof(BENCH_FENS[0])); i++) {
        if (!pos_set_fen(&pos, BENCH_FENS[i])) { printf("bad fen %s\n", BENCH_FENS[i]); continue; }
        engine_new_game();
        printf("\nposition %s\n", BENCH_FENS[i]);
        IterInfo res;
        Move m = search_best_move(&pos, &lim, &res);
        char san[16];
        move_to_san(&pos, m, san);
        printf("bestmove %s  (depth %d, %llu nodes)\n", san, res.depth, (unsigned long long)res.nodes);
        total += res.nodes;
    }
    int64_t ms = now_ms() - t0;
    printf("\nbench: %llu nodes %lld ms %llu nps\n", (unsigned long long)total, (long long)ms,
           (unsigned long long)(ms ? total * 1000 / ms : 0));
    return 0;
}

/* ====================================================================== */
/*  Self-play                                                             */
/* ====================================================================== */

#define SELFPLAY_MAX_PLIES 600

static Move choose_move(int level, int ply, unsigned seed, int time_override_ms) {
    const Level *lv = &LEVELS[level];
    if (lv->book && ply < BOOK_MAX_PLY) {
        Move m = book_move(&pos, seed);
        if (m != NO_MOVE) return m;
    }
    SearchLimits lim;
    level_search_limits(level, &lim);
    if (time_override_ms) lim.time_ms = time_override_ms;
    return search_best_move(&pos, &lim, NULL);
}

/* levels are 1-based here, as shown to the user */
int run_selfplay(int games, int levelA, int levelB, int time_override_ms) {
    /* indexed by STATUS_*; a game still "ongoing" stopped at the move limit */
    static const char *const ENDINGS[] = { "move limit", "checkmate", "stalemate", "repetition", "fifty-move", "material" };
    int winsA = 0, winsB = 0, draws = 0;

    for (int g = 0; g < games; g++) {
        pos_set_fen(&pos, START_FEN);
        engine_new_game();
        int aIsWhite = (g % 2) == 0;
        int status, plies = 0;
        char line[4096] = "";

        while ((status = game_status(&pos)) == STATUS_ONGOING && plies < SELFPLAY_MAX_PLIES) {
            int level = ((pos.side == WHITE) == aIsWhite) ? levelA : levelB;
            Move m = choose_move(level - 1, plies, (unsigned)(g * 7919 + plies * 31 + 1), time_override_ms);
            char san[16];
            move_to_san(&pos, m, san);
            if (strlen(line) < sizeof(line) - 32) {
                if (pos.side == WHITE) sprintf(line + strlen(line), "%d.", pos.fullmove);
                strcat(line, san);
                strcat(line, " ");
            }
            if (!make_move(&pos, m)) { printf("ILLEGAL MOVE RETURNED BY ENGINE!\n"); return 1; }
            plies++;
        }

        const char *result = "1/2-1/2";
        if (status == STATUS_CHECKMATE) {
            int whiteWon = pos.side == BLACK;   /* the side to move is mated */
            result = whiteWon ? "1-0" : "0-1";
            if (whiteWon == aIsWhite) winsA++; else winsB++;
        } else {
            draws++;
        }
        printf("Game %d (A=%s): %s by %s after %d plies\n  %s\n", g + 1, aIsWhite ? "white" : "black", result,
               ENDINGS[status], plies, line);
        fflush(stdout);
    }
    printf("\nLevel %d vs level %d: +%d -%d =%d\n", levelA, levelB, winsA, winsB, draws);
    return 0;
}
