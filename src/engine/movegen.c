/*
 * Move generation: pseudo-legal generator, legal filter, perft.
 *
 * The order in which moves are generated matters to the search (equal-scored
 * moves are tried in generation order), so it is kept stable:
 * pawns, knights, diagonal sliders, straight sliders, king, castling.
 */
#include "movegen.h"
#include "bitboard.h"
#include "position.h"

static int add_promotions(Move *list, int n, int from, int to, int queen_only) {
    list[n++] = MAKE_MOVE(from, to, QUEEN, 0);
    if (!queen_only) {
        list[n++] = MAKE_MOVE(from, to, KNIGHT, 0);
        list[n++] = MAKE_MOVE(from, to, ROOK, 0);
        list[n++] = MAKE_MOVE(from, to, BISHOP, 0);
    }
    return n;
}

static int gen_pawn_moves(const Position *p, Move *list, int n, int captures_only) {
    int us = p->side;
    U64 enemies = p->occ[us ^ 1], all = p->all;
    int push = PAWN_PUSH(us);
    U64 promoRank = us == WHITE ? RANK_8_BB : RANK_1_BB;
    int startRank = us == WHITE ? 1 : 6;

    U64 pawns = pieces(p, us, PAWN);
    while (pawns) {
        int from = poplsb(&pawns);

        /* pushes */
        int to = from + push;
        if (to >= 0 && to < 64 && !(all & BIT(to))) {
            if (BIT(to) & promoRank) {
                n = add_promotions(list, n, from, to, captures_only);
            } else if (!captures_only) {
                list[n++] = MAKE_MOVE(from, to, 0, 0);
                if (SQ_RANK(from) == startRank && !(all & BIT(to + push)))
                    list[n++] = MAKE_MOVE(from, to + push, 0, FLAG_DOUBLE);
            }
        }

        /* captures */
        U64 caps = pawnAttacks[us][from] & enemies;
        while (caps) {
            to = poplsb(&caps);
            if (BIT(to) & promoRank) n = add_promotions(list, n, from, to, 0);
            else list[n++] = MAKE_MOVE(from, to, 0, 0);
        }
        if (p->ep != NO_SQ && (pawnAttacks[us][from] & BIT(p->ep)))
            list[n++] = MAKE_MOVE(from, p->ep, 0, FLAG_EP);
    }
    return n;
}

static int add_moves_to(Move *list, int n, int from, U64 targets) {
    while (targets) list[n++] = MAKE_MOVE(from, poplsb(&targets), 0, 0);
    return n;
}

/* castling: squares between king and rook empty, king not passing through check */
static int gen_castling(const Position *p, Move *list, int n) {
    int them = p->side ^ 1;
    U64 all = p->all;
    if (p->side == WHITE) {
        if ((p->castle & CASTLE_WK) && !(all & (BIT(SQ_F1) | BIT(SQ_G1))) &&
            !is_attacked(p, SQ_E1, them) && !is_attacked(p, SQ_F1, them) && !is_attacked(p, SQ_G1, them))
            list[n++] = MAKE_MOVE(SQ_E1, SQ_G1, 0, FLAG_CASTLE);
        if ((p->castle & CASTLE_WQ) && !(all & (BIT(SQ_B1) | BIT(SQ_C1) | BIT(SQ_D1))) &&
            !is_attacked(p, SQ_E1, them) && !is_attacked(p, SQ_D1, them) && !is_attacked(p, SQ_C1, them))
            list[n++] = MAKE_MOVE(SQ_E1, SQ_C1, 0, FLAG_CASTLE);
    } else {
        if ((p->castle & CASTLE_BK) && !(all & (BIT(SQ_F8) | BIT(SQ_G8))) &&
            !is_attacked(p, SQ_E8, them) && !is_attacked(p, SQ_F8, them) && !is_attacked(p, SQ_G8, them))
            list[n++] = MAKE_MOVE(SQ_E8, SQ_G8, 0, FLAG_CASTLE);
        if ((p->castle & CASTLE_BQ) && !(all & (BIT(SQ_B8) | BIT(SQ_C8) | BIT(SQ_D8))) &&
            !is_attacked(p, SQ_E8, them) && !is_attacked(p, SQ_D8, them) && !is_attacked(p, SQ_C8, them))
            list[n++] = MAKE_MOVE(SQ_E8, SQ_C8, 0, FLAG_CASTLE);
    }
    return n;
}

int gen_pseudo_moves(const Position *p, Move *list, int captures_only) {
    int us = p->side;
    U64 all = p->all;
    U64 targets = captures_only ? p->occ[us ^ 1] : ~p->occ[us];
    int n = gen_pawn_moves(p, list, 0, captures_only);

    U64 b = pieces(p, us, KNIGHT);
    while (b) { int from = poplsb(&b); n = add_moves_to(list, n, from, knightAttacks[from] & targets); }

    b = pieces(p, us, BISHOP) | pieces(p, us, QUEEN);
    while (b) { int from = poplsb(&b); n = add_moves_to(list, n, from, bishop_attacks(from, all) & targets); }

    b = pieces(p, us, ROOK) | pieces(p, us, QUEEN);
    while (b) { int from = poplsb(&b); n = add_moves_to(list, n, from, rook_attacks(from, all) & targets); }

    b = pieces(p, us, KING);
    if (b) {
        int from = lsb(b);
        n = add_moves_to(list, n, from, kingAttacks[from] & targets);
        if (!captures_only) n = gen_castling(p, list, n);
    }
    return n;
}

int gen_legal(Position *p, Move *list) {
    Move pseudo[MAX_MOVES];
    int n = gen_pseudo_moves(p, pseudo, 0), legal = 0;
    for (int i = 0; i < n; i++) {
        if (make_move(p, pseudo[i])) {
            unmake_move(p);
            list[legal++] = pseudo[i];
        }
    }
    return legal;
}

int is_capture(const Position *p, Move m) {
    return (m & FLAG_EP) || p->sq[MOVE_TO(m)] != NO_PIECE;
}

U64 perft(Position *p, int depth) {
    if (depth == 0) return 1;
    Move list[MAX_MOVES];
    int n = gen_pseudo_moves(p, list, 0);
    U64 total = 0;
    for (int i = 0; i < n; i++) {
        if (!make_move(p, list[i])) continue;
        total += perft(p, depth - 1);
        unmake_move(p);
    }
    return total;
}

/* ====================================================================== */
/*  Static exchange evaluation                                            */
/* ====================================================================== */

const int SEE_VALUE[6] = { 100, 320, 330, 500, 900, 20000 };

/* all pieces of both colours attacking s, given an occupancy */
static U64 attackers_to(const Position *p, int s, U64 occ) {
    return (pawnAttacks[BLACK][s] & pieces(p, WHITE, PAWN)) |
           (pawnAttacks[WHITE][s] & pieces(p, BLACK, PAWN)) |
           (knightAttacks[s] & pieces_both(p, KNIGHT)) |
           (kingAttacks[s] & pieces_both(p, KING)) |
           (bishop_attacks(s, occ) & (pieces_both(p, BISHOP) | pieces_both(p, QUEEN))) |
           (rook_attacks(s, occ) & (pieces_both(p, ROOK) | pieces_both(p, QUEEN)));
}

static inline int max_int(int a, int b) { return a > b ? a : b; }

int see(const Position *p, Move m) {
    int from = MOVE_FROM(m), to = MOVE_TO(m);
    int gain[40], d = 0;
    U64 occ = p->all;
    int attackerType = PTYPE(p->sq[from]);
    if (m & FLAG_EP) {
        gain[0] = SEE_VALUE[PAWN];
        occ ^= BIT(to - PAWN_PUSH(p->side));
    } else {
        gain[0] = p->sq[to] != NO_PIECE ? SEE_VALUE[PTYPE(p->sq[to])] : 0;
    }

    /* play out the exchange, always recapturing with the least valuable attacker */
    int side = p->side;
    U64 fromSet = BIT(from);
    for (;;) {
        d++;
        gain[d] = SEE_VALUE[attackerType] - gain[d - 1];
        if (max_int(-gain[d - 1], gain[d]) < 0) break;   /* neither side can improve: stop early */
        occ ^= fromSet;
        side ^= 1;
        U64 att = attackers_to(p, to, occ) & occ & p->occ[side];
        if (!att || d >= 38) break;
        fromSet = 0;
        for (int t = PAWN; t <= KING; t++) {
            U64 s = att & pieces(p, side, t);
            if (s) { fromSet = s & (0 - s); attackerType = t; break; }
        }
        if (!fromSet) break;
    }

    /* negamax the gain list back to the root: each side may stop capturing */
    while (--d) gain[d - 1] = -max_int(-gain[d - 1], gain[d]);
    return gain[0];
}
