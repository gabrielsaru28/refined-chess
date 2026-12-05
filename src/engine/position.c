/*
 * Board state: Zobrist hashing, FEN input/output, make/unmake.
 */
#include "position.h"
#include "bitboard.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char PIECE_CHARS[] = "PNBRQKpnbrqk";

/* ====================================================================== */
/*  Zobrist keys                                                          */
/* ====================================================================== */

static U64 zobristPiece[12][64];
static U64 zobristSide;
static U64 zobristCastle[16];
static U64 zobristEpFile[8];

/* castling rights that survive a move touching each square */
static int castleKeepMask[64];

/* xorshift64*: fixed seed so hash keys are identical on every run */
static U64 rng_next(U64 *state) {
    U64 x = *state;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    *state = x;
    return x * 0x2545F4914F6CDD1DULL;
}

void zobrist_init(void) {
    U64 seed = 0x9E3779B97F4A7C15ULL;
    for (int p = 0; p < 12; p++)
        for (int s = 0; s < 64; s++) zobristPiece[p][s] = rng_next(&seed);
    zobristSide = rng_next(&seed);
    for (int i = 0; i < 16; i++) zobristCastle[i] = rng_next(&seed);
    for (int i = 0; i < 8; i++) zobristEpFile[i] = rng_next(&seed);

    for (int s = 0; s < 64; s++) castleKeepMask[s] = CASTLE_ALL;
    castleKeepMask[SQ_A1] &= ~CASTLE_WQ;
    castleKeepMask[SQ_E1] &= ~(CASTLE_WK | CASTLE_WQ);
    castleKeepMask[SQ_H1] &= ~CASTLE_WK;
    castleKeepMask[SQ_A8] &= ~CASTLE_BQ;
    castleKeepMask[SQ_E8] &= ~(CASTLE_BK | CASTLE_BQ);
    castleKeepMask[SQ_H8] &= ~CASTLE_BK;
}

U64 pos_compute_key(const Position *p) {
    U64 k = 0;
    for (int s = 0; s < 64; s++)
        if (p->sq[s] != NO_PIECE) k ^= zobristPiece[p->sq[s]][s];
    if (p->side == BLACK) k ^= zobristSide;
    k ^= zobristCastle[p->castle];
    if (p->ep != NO_SQ) k ^= zobristEpFile[SQ_FILE(p->ep)];
    return k;
}

/* ====================================================================== */
/*  Piece placement                                                       */
/* ====================================================================== */

static inline void put_piece(Position *p, int s, int pc) {
    p->bb[pc] |= BIT(s);
    p->occ[PCOLOR(pc)] |= BIT(s);
    p->all |= BIT(s);
    p->sq[s] = pc;
    p->key ^= zobristPiece[pc][s];
}

static inline void remove_piece(Position *p, int s) {
    int pc = p->sq[s];
    p->bb[pc] &= ~BIT(s);
    p->occ[PCOLOR(pc)] &= ~BIT(s);
    p->all &= ~BIT(s);
    p->sq[s] = NO_PIECE;
    p->key ^= zobristPiece[pc][s];
}

static inline void move_piece(Position *p, int from, int to) {
    int pc = p->sq[from];
    remove_piece(p, from);
    put_piece(p, to, pc);
}

/* rook squares for a castling move, given the king's destination */
static void castle_rook_squares(int kingTo, int *rookFrom, int *rookTo) {
    switch (kingTo) {
        case SQ_G1: *rookFrom = SQ_H1; *rookTo = SQ_F1; break;
        case SQ_C1: *rookFrom = SQ_A1; *rookTo = SQ_D1; break;
        case SQ_G8: *rookFrom = SQ_H8; *rookTo = SQ_F8; break;
        default:    *rookFrom = SQ_A8; *rookTo = SQ_D8; break;   /* SQ_C8 */
    }
}

/* ====================================================================== */
/*  Attacks                                                               */
/* ====================================================================== */

int is_attacked(const Position *p, int s, int by) {
    if (pawnAttacks[by ^ 1][s] & pieces(p, by, PAWN)) return 1;
    if (knightAttacks[s] & pieces(p, by, KNIGHT)) return 1;
    if (kingAttacks[s] & pieces(p, by, KING)) return 1;
    U64 diagonal = pieces(p, by, BISHOP) | pieces(p, by, QUEEN);
    if (diagonal && (bishop_attacks(s, p->all) & diagonal)) return 1;
    U64 straight = pieces(p, by, ROOK) | pieces(p, by, QUEEN);
    if (straight && (rook_attacks(s, p->all) & straight)) return 1;
    return 0;
}

int in_check(const Position *p, int side) {
    U64 k = pieces(p, side, KING);
    if (!k) return 0;
    return is_attacked(p, lsb(k), side ^ 1);
}

int has_non_pawn_material(const Position *p, int side) {
    return (pieces(p, side, KNIGHT) | pieces(p, side, BISHOP) |
            pieces(p, side, ROOK) | pieces(p, side, QUEEN)) != 0;
}

/* ====================================================================== */
/*  FEN                                                                   */
/* ====================================================================== */

static const char *skip_spaces(const char *c) { while (*c == ' ') c++; return c; }
static const char *skip_field(const char *c) { while (*c && *c != ' ') c++; return c; }

/* drop castling rights whose king or rook is not on its original square */
static void sanitize_castling(Position *np) {
    if (np->sq[SQ_E1] != MAKE_PIECE(WHITE, KING)) np->castle &= ~(CASTLE_WK | CASTLE_WQ);
    if (np->sq[SQ_H1] != MAKE_PIECE(WHITE, ROOK)) np->castle &= ~CASTLE_WK;
    if (np->sq[SQ_A1] != MAKE_PIECE(WHITE, ROOK)) np->castle &= ~CASTLE_WQ;
    if (np->sq[SQ_E8] != MAKE_PIECE(BLACK, KING)) np->castle &= ~(CASTLE_BK | CASTLE_BQ);
    if (np->sq[SQ_H8] != MAKE_PIECE(BLACK, ROOK)) np->castle &= ~CASTLE_BK;
    if (np->sq[SQ_A8] != MAKE_PIECE(BLACK, ROOK)) np->castle &= ~CASTLE_BQ;
}

int pos_set_fen(Position *p, const char *fen) {
    Position np;
    memset(&np, 0, sizeof(np));
    for (int s = 0; s < 64; s++) np.sq[s] = NO_PIECE;
    np.ep = NO_SQ;
    np.fullmove = 1;

    /* 1. piece placement */
    const char *c = fen;
    int r = 7, f = 0;
    while (*c && *c != ' ') {
        char ch = *c++;
        if (ch == '/') { r--; f = 0; if (r < 0) return 0; continue; }
        if (ch >= '1' && ch <= '8') { f += ch - '0'; if (f > 8) return 0; continue; }
        const char *q = strchr(PIECE_CHARS, ch);
        if (!q || f > 7) return 0;
        put_piece(&np, MAKE_SQ(r, f), (int)(q - PIECE_CHARS));
        f++;
    }
    if (popcnt(pieces(&np, WHITE, KING)) != 1 || popcnt(pieces(&np, BLACK, KING)) != 1) return 0;

    /* 2. side to move */
    c = skip_spaces(c);
    np.side = (*c == 'b') ? BLACK : WHITE;
    if (*c) c++;

    /* 3. castling rights */
    c = skip_spaces(c);
    for (; *c && *c != ' '; c++) {
        switch (*c) {
            case 'K': np.castle |= CASTLE_WK; break;
            case 'Q': np.castle |= CASTLE_WQ; break;
            case 'k': np.castle |= CASTLE_BK; break;
            case 'q': np.castle |= CASTLE_BQ; break;
        }
    }
    sanitize_castling(&np);

    /* 4. en passant: kept only if a pawn can actually capture, so equal positions hash equally */
    c = skip_spaces(c);
    if (*c && *c != '-' && c[1]) {
        int ef = c[0] - 'a', er = c[1] - '1';
        if (ef >= 0 && ef < 8 && (er == 2 || er == 5)) {
            int eps = MAKE_SQ(er, ef);
            if (pawnAttacks[np.side ^ 1][eps] & pieces(&np, np.side, PAWN)) np.ep = eps;
        }
    }
    c = skip_field(c);

    /* 5-6. move counters */
    c = skip_spaces(c);
    if (*c) np.halfmove = atoi(c);
    c = skip_spaces(skip_field(c));
    if (*c) { np.fullmove = atoi(c); if (np.fullmove < 1) np.fullmove = 1; }

    /* the side that just moved must not be in check */
    if (in_check(&np, np.side ^ 1)) return 0;
    np.key = pos_compute_key(&np);
    *p = np;
    return 1;
}

void pos_get_fen(const Position *p, char *out) {
    char *o = out;
    for (int r = 7; r >= 0; r--) {
        int empty = 0;
        for (int f = 0; f < 8; f++) {
            int pc = p->sq[MAKE_SQ(r, f)];
            if (pc == NO_PIECE) { empty++; continue; }
            if (empty) { *o++ = (char)('0' + empty); empty = 0; }
            *o++ = PIECE_CHARS[pc];
        }
        if (empty) *o++ = (char)('0' + empty);
        if (r) *o++ = '/';
    }
    *o++ = ' ';
    *o++ = p->side == WHITE ? 'w' : 'b';
    *o++ = ' ';
    if (!p->castle) *o++ = '-';
    if (p->castle & CASTLE_WK) *o++ = 'K';
    if (p->castle & CASTLE_WQ) *o++ = 'Q';
    if (p->castle & CASTLE_BK) *o++ = 'k';
    if (p->castle & CASTLE_BQ) *o++ = 'q';
    *o++ = ' ';
    if (p->ep == NO_SQ) *o++ = '-';
    else { *o++ = (char)('a' + SQ_FILE(p->ep)); *o++ = (char)('1' + SQ_RANK(p->ep)); }
    sprintf(o, " %d %d", p->halfmove, p->fullmove);
}

/* ====================================================================== */
/*  Make / unmake                                                         */
/* ====================================================================== */

static Undo *push_undo(Position *p, Move m) {
    Undo *u = &p->hist[p->hply++];
    u->move = m;
    u->captured = NO_PIECE;
    u->castle = p->castle;
    u->ep = p->ep;
    u->halfmove = p->halfmove;
    u->key = p->key;
    return u;
}

static void clear_ep(Position *p) {
    if (p->ep != NO_SQ) p->key ^= zobristEpFile[SQ_FILE(p->ep)];
    p->ep = NO_SQ;
}

int make_move(Position *p, Move m) {
    int from = MOVE_FROM(m), to = MOVE_TO(m), promo = MOVE_PROMO(m);
    int us = p->side, them = us ^ 1;
    int piece = p->sq[from];
    Undo *u = push_undo(p, m);
    u->captured = p->sq[to];

    clear_ep(p);
    p->halfmove++;

    /* capture */
    if (m & FLAG_EP) {
        int capSq = to - PAWN_PUSH(us);
        u->captured = p->sq[capSq];
        remove_piece(p, capSq);
    } else if (u->captured != NO_PIECE) {
        remove_piece(p, to);
        p->halfmove = 0;
    }
    move_piece(p, from, to);

    /* pawn specials, castling rook */
    if (PTYPE(piece) == PAWN) {
        p->halfmove = 0;
        if (promo) {
            remove_piece(p, to);
            put_piece(p, to, MAKE_PIECE(us, promo));
        } else if (m & FLAG_DOUBLE) {
            /* only set the ep square when a capture is possible (keeps hashing exact) */
            int eps = from + PAWN_PUSH(us);
            if (pawnAttacks[us][eps] & pieces(p, them, PAWN)) {
                p->ep = eps;
                p->key ^= zobristEpFile[SQ_FILE(eps)];
            }
        }
    } else if (m & FLAG_CASTLE) {
        int rf, rt;
        castle_rook_squares(to, &rf, &rt);
        move_piece(p, rf, rt);
    }

    p->key ^= zobristCastle[p->castle];
    p->castle &= castleKeepMask[from] & castleKeepMask[to];
    p->key ^= zobristCastle[p->castle];

    p->side = them;
    p->key ^= zobristSide;
    if (us == BLACK) p->fullmove++;

    if (in_check(p, us)) {   /* pseudo-legal move left our king in check */
        unmake_move(p);
        return 0;
    }
    return 1;
}

void unmake_move(Position *p) {
    Undo *u = &p->hist[--p->hply];
    Move m = u->move;
    int from = MOVE_FROM(m), to = MOVE_TO(m);
    p->side ^= 1;
    int us = p->side;
    if (us == BLACK) p->fullmove--;

    if (MOVE_PROMO(m)) {
        remove_piece(p, to);
        put_piece(p, to, MAKE_PIECE(us, PAWN));
    }
    move_piece(p, to, from);
    if (m & FLAG_EP) put_piece(p, to - PAWN_PUSH(us), u->captured);
    else if (u->captured != NO_PIECE) put_piece(p, to, u->captured);

    if (m & FLAG_CASTLE) {
        int rf, rt;
        castle_rook_squares(to, &rf, &rt);
        move_piece(p, rt, rf);
    }
    p->castle = u->castle;
    p->ep = u->ep;
    p->halfmove = u->halfmove;
    p->key = u->key;
}

void make_null_move(Position *p) {
    push_undo(p, NO_MOVE);
    clear_ep(p);
    p->halfmove = 0;            /* repetition detection must not look across a null move */
    p->side ^= 1;
    p->key ^= zobristSide;
}

void unmake_null_move(Position *p) {
    Undo *u = &p->hist[--p->hply];
    p->side ^= 1;
    p->castle = u->castle;
    p->ep = u->ep;
    p->halfmove = u->halfmove;
    p->key = u->key;
}

int repetition_count(const Position *p) {
    int count = 0;
    int oldest = p->hply - p->halfmove;
    if (oldest < 0) oldest = 0;
    for (int i = p->hply - 2; i >= oldest; i -= 2)
        if (p->hist[i].key == p->key) count++;
    return count;
}
