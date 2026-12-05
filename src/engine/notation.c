/*
 * Move notation: UCI coordinates ("e7e8q") and standard algebraic ("exd8=Q+").
 */
#include "engine.h"

#include <string.h>

static const char PIECE_LETTERS[] = "PNBRQK";

static char *put_square(char *o, int sq) {
    *o++ = (char)('a' + SQ_FILE(sq));
    *o++ = (char)('1' + SQ_RANK(sq));
    return o;
}

void move_to_uci(Move m, char *out) {
    if (m == NO_MOVE) { strcpy(out, "0000"); return; }
    char *o = put_square(out, MOVE_FROM(m));
    o = put_square(o, MOVE_TO(m));
    if (MOVE_PROMO(m)) *o++ = " nbrq"[MOVE_PROMO(m)];
    *o = 0;
}

static int promo_from_char(char c) {
    switch (c) {
        case 'n': case 'N': return KNIGHT;
        case 'b': case 'B': return BISHOP;
        case 'r': case 'R': return ROOK;
        case 'q': case 'Q': return QUEEN;
        default: return 0;
    }
}

Move parse_uci_move(Position *p, const char *s) {
    if (!s || strlen(s) < 4) return NO_MOVE;
    int from = MAKE_SQ(s[1] - '1', s[0] - 'a');
    int to = MAKE_SQ(s[3] - '1', s[2] - 'a');
    int promo = s[4] ? promo_from_char(s[4]) : 0;

    Move list[MAX_MOVES];
    int n = gen_legal(p, list);
    for (int i = 0; i < n; i++)
        if (MOVE_FROM(list[i]) == from && MOVE_TO(list[i]) == to && MOVE_PROMO(list[i]) == promo)
            return list[i];
    return NO_MOVE;
}

/* file and/or rank of the origin when another identical piece can reach the same square */
static char *put_disambiguation(Position *p, Move m, char *o) {
    int from = MOVE_FROM(m), to = MOVE_TO(m), pc = p->sq[from];
    Move list[MAX_MOVES];
    int n = gen_legal(p, list);
    int ambiguous = 0, sameFile = 0, sameRank = 0;
    for (int i = 0; i < n; i++) {
        int other = MOVE_FROM(list[i]);
        if (list[i] != m && MOVE_TO(list[i]) == to && other != from && p->sq[other] == pc) {
            ambiguous = 1;
            if (SQ_FILE(other) == SQ_FILE(from)) sameFile = 1;
            if (SQ_RANK(other) == SQ_RANK(from)) sameRank = 1;
        }
    }
    if (!ambiguous) return o;
    if (!sameFile) *o++ = (char)('a' + SQ_FILE(from));
    else if (!sameRank) *o++ = (char)('1' + SQ_RANK(from));
    else o = put_square(o, from);
    return o;
}

void move_to_san(Position *p, Move m, char *out) {
    char *o = out;
    int from = MOVE_FROM(m), to = MOVE_TO(m);
    int type = PTYPE(p->sq[from]);

    if (m & FLAG_CASTLE) {
        strcpy(o, SQ_FILE(to) == 6 ? "O-O" : "O-O-O");
        o += strlen(o);
    } else {
        int capture = is_capture(p, m);
        if (type == PAWN) {
            if (capture) { *o++ = (char)('a' + SQ_FILE(from)); *o++ = 'x'; }
        } else {
            *o++ = PIECE_LETTERS[type];
            o = put_disambiguation(p, m, o);
            if (capture) *o++ = 'x';
        }
        o = put_square(o, to);
        if (MOVE_PROMO(m)) { *o++ = '='; *o++ = PIECE_LETTERS[MOVE_PROMO(m)]; }
    }

    /* check / mate suffix */
    if (make_move(p, m)) {
        if (in_check(p, p->side)) {
            Move replies[MAX_MOVES];
            *o++ = gen_legal(p, replies) ? '+' : '#';
        }
        unmake_move(p);
    }
    *o = 0;
}
