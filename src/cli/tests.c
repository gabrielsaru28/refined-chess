/*
 * Correctness suite: perft node counts against published reference values,
 * incremental hash verification and FEN round trips.
 */
#include "cli.h"

#include <stdio.h>

typedef struct { const char *fen; int depth; U64 expected; } PerftCase;

#define KIWIPETE "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1"
#define POS3     "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1"
#define POS4     "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1"
#define POS4_MIR "r2q1rk1/pP1p2pp/Q4n2/bbp1p3/Np6/1B3NBn/pPPP1PPP/R3K2R b KQ - 0 1"
#define POS5     "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8"
#define POS6     "r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10"

static const PerftCase PERFT_CASES[] = {
    { START_FEN, 1, 20ULL },
    { START_FEN, 2, 400ULL },
    { START_FEN, 3, 8902ULL },
    { START_FEN, 4, 197281ULL },
    { START_FEN, 5, 4865609ULL },
    { START_FEN, 6, 119060324ULL },
    { KIWIPETE, 1, 48ULL },
    { KIWIPETE, 2, 2039ULL },
    { KIWIPETE, 3, 97862ULL },
    { KIWIPETE, 4, 4085603ULL },
    { KIWIPETE, 5, 193690690ULL },
    { POS3, 5, 674624ULL },
    { POS3, 6, 11030083ULL },
    { POS3, 7, 178633661ULL },
    { POS4, 4, 422333ULL },
    { POS4, 5, 15833292ULL },
    { POS4_MIR, 5, 15833292ULL },
    { POS5, 4, 2103487ULL },
    { POS5, 5, 89941194ULL },
    { POS6, 4, 3894594ULL },
    { POS6, 5, 164075551ULL },
    /* en passant, castling and promotion edge cases */
    { "3k4/3p4/8/K1P4r/8/8/8/8 b - - 0 1", 6, 1134888ULL },
    { "8/8/4k3/8/2p5/8/B2P2K1/8 w - - 0 1", 6, 1015133ULL },
    { "8/8/1k6/2b5/2pP4/8/5K2/8 b - d3 0 1", 6, 1440467ULL },
    { "5k2/8/8/8/8/8/8/4K2R w K - 0 1", 6, 661072ULL },
    { "3k4/8/8/8/8/8/8/R3K3 w Q - 0 1", 6, 803711ULL },
    { "r3k2r/1b4bq/8/8/8/8/7B/R3K2R w KQkq - 0 1", 4, 1274206ULL },
    { "r3k2r/8/3Q4/8/8/5q2/8/R3K2R b KQkq - 0 1", 4, 1720476ULL },
    { "2K2r2/4P3/8/8/8/8/8/3k4 w - - 0 1", 6, 3821001ULL },
    { "8/8/1P2K3/8/2n5/1q6/8/5k2 b - - 0 1", 5, 1004658ULL },
    { "4k3/1P6/8/8/8/8/K7/8 w - - 0 1", 6, 217342ULL },
    { "8/P1k5/K7/8/8/8/8/8 w - - 0 1", 6, 92683ULL },
    { "K1k5/8/P7/8/8/8/8/8 w - - 0 1", 6, 2217ULL },
    { "8/k1P5/8/1K6/8/8/8/8 w - - 0 1", 7, 567584ULL },
    { "8/8/2k5/5q2/5n2/8/5K2/8 b - - 0 1", 4, 23527ULL },
};
#define NUM_PERFT_CASES ((int)(sizeof(PERFT_CASES) / sizeof(PERFT_CASES[0])))

static Position pos;   /* large: kept off the stack */

/* runs every perft case; returns the number of failures */
static int test_perft(U64 *totalNodes) {
    int fails = 0;
    for (int i = 0; i < NUM_PERFT_CASES; i++) {
        const PerftCase *c = &PERFT_CASES[i];
        if (!pos_set_fen(&pos, c->fen)) {
            printf("FAIL  FEN parse: %s\n", c->fen);
            fails++;
            continue;
        }
        U64 key0 = pos.key;
        int64_t t0 = now_ms();
        U64 nodes = perft(&pos, c->depth);
        int64_t ms = now_ms() - t0;
        *totalNodes += nodes;
        /* the position must also be fully restored afterwards */
        int ok = nodes == c->expected && pos.key == key0 && pos.hply == 0;
        printf("%s  depth %d  %12llu  (expected %12llu)  %6lld ms  %s\n", ok ? "PASS" : "FAIL", c->depth,
               (unsigned long long)nodes, (unsigned long long)c->expected, (long long)ms, c->fen);
        if (!ok) fails++;
    }
    return fails;
}

/* perft that compares the incremental hash with a from-scratch hash at every node */
static void perft_hash_check(Position *p, int depth, int *mismatches) {
    if (p->key != pos_compute_key(p)) (*mismatches)++;
    if (depth == 0) return;
    Move list[MAX_MOVES];
    int n = gen_legal(p, list);
    for (int i = 0; i < n; i++) {
        make_move(p, list[i]);
        perft_hash_check(p, depth - 1, mismatches);
        unmake_move(p);
    }
}

static int test_hash(void) {
    static const struct { const char *fen; int depth; } cases[] = { { KIWIPETE, 3 }, { POS3, 4 }, { POS5, 3 } };
    int mismatches = 0;
    for (int i = 0; i < 3; i++) {
        pos_set_fen(&pos, cases[i].fen);
        perft_hash_check(&pos, cases[i].depth, &mismatches);
    }
    printf("%s  incremental hash (%d mismatches)\n", mismatches ? "FAIL" : "PASS", mismatches);
    return mismatches ? 1 : 0;
}

static int test_fen_round_trip(void) {
    static Position copy;
    int fails = 0;
    for (int i = 0; i < NUM_PERFT_CASES; i++) {
        char out[128];
        pos_set_fen(&pos, PERFT_CASES[i].fen);
        pos_get_fen(&pos, out);
        if (!pos_set_fen(&copy, out) || copy.key != pos.key) {
            printf("FAIL  FEN round trip: %s -> %s\n", PERFT_CASES[i].fen, out);
            fails++;
        }
    }
    printf("%s  FEN round trip (%d positions)\n", fails ? "FAIL" : "PASS", NUM_PERFT_CASES);
    return fails ? 1 : 0;
}

int run_perft_suite(void) {
    int64_t t0 = now_ms();
    U64 nodes = 0;
    int fails = test_perft(&nodes);
    int64_t perftMs = now_ms() - t0;
    fails += test_hash();
    fails += test_fen_round_trip();

    printf("\n%d / %d tests failed. perft: %llu nodes in %lld ms (%.1f Mnps)\n", fails, NUM_PERFT_CASES + 2,
           (unsigned long long)nodes, (long long)perftMs, perftMs ? nodes / 1000.0 / perftMs : 0.0);
    return fails ? 1 : 0;
}
