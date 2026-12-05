/*
 * Bitboard helpers and precomputed attack tables (internal).
 */
#ifndef REFINED_BITBOARD_H
#define REFINED_BITBOARD_H

#include "engine.h"

/* ---------------------------------------------------------------------- */
/*  Bit tricks                                                            */
/* ---------------------------------------------------------------------- */

#if defined(_MSC_VER) && !defined(__clang__)
#include <intrin.h>
static inline int lsb(U64 b) { unsigned long i; _BitScanForward64(&i, b); return (int)i; }
static inline int msb(U64 b) { unsigned long i; _BitScanReverse64(&i, b); return (int)i; }
static inline int popcnt(U64 b) { return (int)__popcnt64(b); }
#else
static inline int lsb(U64 b) { return __builtin_ctzll(b); }
static inline int msb(U64 b) { return 63 - __builtin_clzll(b); }
static inline int popcnt(U64 b) { return __builtin_popcountll(b); }
#endif

/* removes and returns the lowest set bit */
static inline int poplsb(U64 *b) { int s = lsb(*b); *b &= *b - 1; return s; }

#define BIT(s) (1ULL << (s))

#define FILE_A_BB 0x0101010101010101ULL
#define FILE_H_BB 0x8080808080808080ULL
#define RANK_1_BB 0x00000000000000FFULL
#define RANK_8_BB 0xFF00000000000000ULL
#define LIGHT_SQUARES_BB 0x55AA55AA55AA55AAULL
#define DARK_SQUARES_BB  0xAA55AA55AA55AA55ULL

/* rank as seen from the given colour's side (0 = own back rank) */
#define RELATIVE_RANK(c, s) ((c) == WHITE ? SQ_RANK(s) : 7 - SQ_RANK(s))
/* the square one step forward for the given colour */
#define PAWN_PUSH(c) ((c) == WHITE ? 8 : -8)

/* ---------------------------------------------------------------------- */
/*  Precomputed tables (filled by bitboard_init)                          */
/* ---------------------------------------------------------------------- */

enum { DIR_N, DIR_NE, DIR_E, DIR_SE, DIR_S, DIR_SW, DIR_W, DIR_NW };

extern U64 knightAttacks[64];
extern U64 kingAttacks[64];
extern U64 pawnAttacks[2][64];      /* squares a pawn of that colour attacks */
extern U64 rays[8][64];             /* empty-board ray from a square, per direction */

extern U64 fileBB[8];
extern U64 adjacentFilesBB[8];
extern U64 passedPawnMask[2][64];   /* squares in front on the same and adjacent files */
extern U64 forwardFileBB[2][64];    /* squares in front on the same file */
extern int squareDistance[64][64];  /* Chebyshev (king-move) distance */

void bitboard_init(void);

/* ---------------------------------------------------------------------- */
/*  Sliding attacks (classical ray method)                                */
/* ---------------------------------------------------------------------- */

/* rays pointing to higher square numbers stop at the lowest blocker */
static inline U64 ray_up(int dir, int sq, U64 occ) {
    U64 a = rays[dir][sq], b = a & occ;
    if (b) a ^= rays[dir][lsb(b)];
    return a;
}
/* rays pointing to lower square numbers stop at the highest blocker */
static inline U64 ray_down(int dir, int sq, U64 occ) {
    U64 a = rays[dir][sq], b = a & occ;
    if (b) a ^= rays[dir][msb(b)];
    return a;
}

static inline U64 bishop_attacks(int sq, U64 occ) {
    return ray_up(DIR_NE, sq, occ) | ray_down(DIR_SE, sq, occ) |
           ray_down(DIR_SW, sq, occ) | ray_up(DIR_NW, sq, occ);
}
static inline U64 rook_attacks(int sq, U64 occ) {
    return ray_up(DIR_N, sq, occ) | ray_up(DIR_E, sq, occ) |
           ray_down(DIR_S, sq, occ) | ray_down(DIR_W, sq, occ);
}
static inline U64 queen_attacks(int sq, U64 occ) {
    return bishop_attacks(sq, occ) | rook_attacks(sq, occ);
}

/* bitboard of one piece type of one colour */
static inline U64 pieces(const Position *p, int color, int type) {
    return p->bb[MAKE_PIECE(color, type)];
}
/* bitboard of one piece type of both colours */
static inline U64 pieces_both(const Position *p, int type) {
    return p->bb[MAKE_PIECE(WHITE, type)] | p->bb[MAKE_PIECE(BLACK, type)];
}

#endif
