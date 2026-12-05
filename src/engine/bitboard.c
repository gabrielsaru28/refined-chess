/*
 * Precomputed attack tables and masks.
 */
#include "bitboard.h"

#include <stdlib.h>

U64 knightAttacks[64];
U64 kingAttacks[64];
U64 pawnAttacks[2][64];
U64 rays[8][64];

U64 fileBB[8];
U64 adjacentFilesBB[8];
U64 passedPawnMask[2][64];
U64 forwardFileBB[2][64];
int squareDistance[64][64];

/* rank / file steps for DIR_N .. DIR_NW */
static const int dirRank[8] = { 1, 1, 0, -1, -1, -1, 0, 1 };
static const int dirFile[8] = { 0, 1, 1, 1, 0, -1, -1, -1 };

static int on_board(int r, int f) { return r >= 0 && r < 8 && f >= 0 && f < 8; }

static void init_leaper_attacks(int sq) {
    static const int knightSteps[8][2] = { {1,2},{2,1},{2,-1},{1,-2},{-1,-2},{-2,-1},{-2,1},{-1,2} };
    int r = SQ_RANK(sq), f = SQ_FILE(sq);
    for (int i = 0; i < 8; i++) {
        int kr = r + knightSteps[i][0], kf = f + knightSteps[i][1];
        if (on_board(kr, kf)) knightAttacks[sq] |= BIT(MAKE_SQ(kr, kf));
        int gr = r + dirRank[i], gf = f + dirFile[i];
        if (on_board(gr, gf)) kingAttacks[sq] |= BIT(MAKE_SQ(gr, gf));
    }
    if (r < 7) {
        if (f > 0) pawnAttacks[WHITE][sq] |= BIT(sq + 7);
        if (f < 7) pawnAttacks[WHITE][sq] |= BIT(sq + 9);
    }
    if (r > 0) {
        if (f > 0) pawnAttacks[BLACK][sq] |= BIT(sq - 9);
        if (f < 7) pawnAttacks[BLACK][sq] |= BIT(sq - 7);
    }
}

static void init_rays(int sq) {
    int r = SQ_RANK(sq), f = SQ_FILE(sq);
    for (int d = 0; d < 8; d++) {
        int rr = r + dirRank[d], ff = f + dirFile[d];
        while (on_board(rr, ff)) {
            rays[d][sq] |= BIT(MAKE_SQ(rr, ff));
            rr += dirRank[d];
            ff += dirFile[d];
        }
    }
}

static void init_pawn_masks(int sq) {
    int r = SQ_RANK(sq), f = SQ_FILE(sq);
    for (int rr = 0; rr < 8; rr++) {
        int color;
        if (rr > r) color = WHITE;
        else if (rr < r) color = BLACK;
        else continue;
        forwardFileBB[color][sq] |= BIT(MAKE_SQ(rr, f));
        passedPawnMask[color][sq] |= BIT(MAKE_SQ(rr, f));
        if (f > 0) passedPawnMask[color][sq] |= BIT(MAKE_SQ(rr, f - 1));
        if (f < 7) passedPawnMask[color][sq] |= BIT(MAKE_SQ(rr, f + 1));
    }
}

void bitboard_init(void) {
    for (int f = 0; f < 8; f++) {
        fileBB[f] = FILE_A_BB << f;
        adjacentFilesBB[f] = (f > 0 ? FILE_A_BB << (f - 1) : 0) | (f < 7 ? FILE_A_BB << (f + 1) : 0);
    }
    for (int sq = 0; sq < 64; sq++) {
        init_leaper_attacks(sq);
        init_rays(sq);
        init_pawn_masks(sq);
        for (int s2 = 0; s2 < 64; s2++) {
            int dr = abs(SQ_RANK(sq) - SQ_RANK(s2)), df = abs(SQ_FILE(sq) - SQ_FILE(s2));
            squareDistance[sq][s2] = dr > df ? dr : df;
        }
    }
}
