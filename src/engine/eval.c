/*
 * Tapered static evaluation.
 *
 * Every term is scored twice, for the middlegame (mg) and the endgame (eg), and
 * the two are blended by the amount of material left on the board (phase).
 *
 *   material + piece-square tables (PeSTO)
 *   pawns:   passed (with king proximity), isolated, doubled
 *   pieces:  mobility, knight outposts, bishop pair, rooks on open files / 7th
 *   king:    attackers on the king zone, pawn shield
 *   endgame: drawish-material scaling, mop-up for won endings
 */
#include "eval.h"
#include "bitboard.h"

#include <stdlib.h>

/* ====================================================================== */
/*  Parameters                                                            */
/* ====================================================================== */

static const int PIECE_VALUE_MG[6] = { 82, 337, 365, 477, 1025, 0 };
static const int PIECE_VALUE_EG[6] = { 94, 281, 297, 512, 936, 0 };
static const int PHASE_WEIGHT[6] = { 0, 1, 1, 2, 4, 0 };          /* 24 = full middlegame */
static const int NON_PAWN_UNITS[6] = { 0, 3, 3, 5, 9, 0 };         /* for endgame rules */

/* PeSTO piece-square tables, from White's view with a8 = index 0 */
static const int PST_MG[6][64] = {
  { 0,0,0,0,0,0,0,0, 98,134,61,95,68,126,34,-11, -6,7,26,31,65,56,25,-20, -14,13,6,21,23,12,17,-23,
    -27,-2,-5,12,17,6,10,-25, -26,-4,-4,-10,3,3,33,-12, -35,-1,-20,-23,-15,24,38,-22, 0,0,0,0,0,0,0,0 },
  { -167,-89,-34,-49,61,-97,-15,-107, -73,-41,72,36,23,62,7,-17, -47,60,37,65,84,129,73,44, -9,17,19,53,37,69,18,22,
    -13,4,16,13,28,19,21,-8, -23,-9,12,10,19,17,25,-16, -29,-53,-12,-3,-1,18,-14,-19, -105,-21,-58,-33,-17,-28,-19,-23 },
  { -29,4,-82,-37,-25,-42,7,-8, -26,16,-18,-13,30,59,18,-47, -16,37,43,40,35,50,37,-2, -4,5,19,50,37,37,7,-2,
    -6,13,13,26,34,12,10,4, 0,15,15,15,14,27,18,10, 4,15,16,0,7,21,33,1, -33,-3,-14,-21,-13,-12,-39,-21 },
  { 32,42,32,51,63,9,31,43, 27,32,58,62,80,67,26,44, -5,19,26,36,17,45,61,16, -24,-11,7,26,24,35,-8,-20,
    -36,-26,-12,-1,9,-7,6,-23, -45,-25,-16,-17,3,0,-5,-33, -44,-16,-20,-9,-1,11,-6,-71, -19,-13,1,17,16,7,-37,-26 },
  { -28,0,29,12,59,44,43,45, -24,-39,-5,1,-16,57,28,54, -13,-17,7,8,29,56,47,57, -27,-27,-16,-16,-1,17,-2,1,
    -9,-26,-9,-10,-2,-4,3,-3, -14,2,-11,-2,-5,2,14,5, -35,-8,11,2,8,15,-3,1, -1,-18,-9,10,-15,-25,-31,-50 },
  { -65,23,16,-15,-56,-34,2,13, 29,-1,-20,-7,-8,-4,-38,-29, -9,24,2,-16,-20,6,22,-22, -17,-20,-12,-27,-30,-25,-14,-36,
    -49,-1,-27,-39,-46,-44,-33,-51, -14,-14,-22,-46,-44,-30,-15,-27, 1,7,-8,-64,-43,-16,9,8, -15,36,12,-54,8,-28,24,14 }
};
static const int PST_EG[6][64] = {
  { 0,0,0,0,0,0,0,0, 178,173,158,134,147,132,165,187, 94,100,85,67,56,53,82,84, 32,24,13,5,-2,4,17,17,
    13,9,-3,-7,-7,-8,3,-1, 4,7,-6,1,0,-5,-1,-8, 13,8,8,10,13,0,2,-7, 0,0,0,0,0,0,0,0 },
  { -58,-38,-13,-28,-31,-27,-63,-99, -25,-8,-25,-2,-9,-25,-24,-52, -24,-20,10,9,-1,-9,-19,-41, -17,3,22,22,22,11,8,-18,
    -18,-6,16,25,16,17,4,-18, -23,-3,-1,15,10,-3,-20,-22, -42,-20,-10,-5,-2,-20,-23,-44, -29,-51,-23,-15,-22,-18,-50,-64 },
  { -14,-21,-11,-8,-7,-9,-17,-24, -8,-4,7,-12,-3,-13,-4,-14, 2,-8,0,-1,-2,6,0,4, -3,9,12,9,14,10,3,2,
    -6,3,13,19,7,10,-3,-9, -12,-3,8,10,13,3,-7,-15, -14,-18,-7,-1,4,-9,-15,-27, -23,-9,-23,-5,-9,-16,-5,-17 },
  { 13,10,18,15,12,12,8,5, 11,13,13,11,-3,3,8,3, 7,7,7,5,4,-3,-5,-3, 4,3,13,1,2,1,-1,2,
    3,5,8,4,-5,-6,-8,-11, -4,0,-5,-1,-7,-12,-8,-16, -6,-6,0,2,-9,-9,-11,-3, -9,2,3,-1,-5,-13,4,-20 },
  { -9,22,22,27,27,19,10,20, -17,20,32,41,58,25,30,0, -20,6,9,49,47,35,19,9, 3,22,24,45,57,40,57,36,
    -18,28,19,47,31,34,39,23, -16,-27,15,6,9,17,10,5, -22,-23,-30,-16,-16,-23,-36,-32, -33,-28,-22,-43,-5,-32,-20,-41 },
  { -74,-35,-18,-18,-11,15,4,-17, -12,17,14,17,17,38,23,11, 10,17,23,15,20,45,44,13, -8,22,24,27,26,33,26,3,
    -18,-4,21,24,27,23,9,-11, -19,-3,11,21,23,16,7,-9, -27,-11,4,13,14,4,-5,-17, -53,-34,-21,-11,-28,-14,-24,-43 }
};

/* passed pawn bonus by relative rank */
static const int PASSED_MG[8] = { 0, 2, 5, 12, 25, 45, 70, 0 };
static const int PASSED_EG[8] = { 0, 8, 12, 22, 42, 75, 120, 0 };

/* mobility: score = (safe squares - center) * weight */
typedef struct { int center, mg, eg, kingAttackWeight; } PieceActivity;
static const PieceActivity ACTIVITY[6] = {
    [KNIGHT] = { 4, 4, 4, 2 },
    [BISHOP] = { 6, 5, 5, 2 },
    [ROOK]   = { 7, 2, 4, 3 },
    [QUEEN]  = { 14, 1, 2, 5 },
};

#define TEMPO_BONUS        12
#define KING_ATTACK_MAX    500

/* material + PST per piece and square, filled by eval_init */
static int tableMg[12][64], tableEg[12][64];

void eval_init(void) {
    for (int t = 0; t < 6; t++)
        for (int s = 0; s < 64; s++) {
            /* the source tables are written a8-first, so White's squares are mirrored */
            tableMg[MAKE_PIECE(WHITE, t)][s] = PIECE_VALUE_MG[t] + PST_MG[t][s ^ 56];
            tableEg[MAKE_PIECE(WHITE, t)][s] = PIECE_VALUE_EG[t] + PST_EG[t][s ^ 56];
            tableMg[MAKE_PIECE(BLACK, t)][s] = PIECE_VALUE_MG[t] + PST_MG[t][s];
            tableEg[MAKE_PIECE(BLACK, t)][s] = PIECE_VALUE_EG[t] + PST_EG[t][s];
        }
}

/* ====================================================================== */
/*  Evaluation state                                                      */
/* ====================================================================== */

typedef struct {
    const Position *pos;
    int mg[2], eg[2];
    int phase;
    int nonPawn[2];          /* NON_PAWN_UNITS per side */
    U64 pawns[2];
    U64 pawnCover[2];        /* squares attacked by each side's pawns */
    int king[2];
    U64 kingZone[2];
    int kingAttackers[2];    /* pieces of this side attacking the enemy king zone */
    int kingAttackWeight[2];
} Eval;

static inline void add(Eval *e, int c, int mg, int eg) { e->mg[c] += mg; e->eg[c] += eg; }

static void eval_init_state(Eval *e, const Position *p) {
    *e = (Eval){ .pos = p };
    e->pawns[WHITE] = pieces(p, WHITE, PAWN);
    e->pawns[BLACK] = pieces(p, BLACK, PAWN);
    e->pawnCover[WHITE] = ((e->pawns[WHITE] & ~FILE_A_BB) << 7) | ((e->pawns[WHITE] & ~FILE_H_BB) << 9);
    e->pawnCover[BLACK] = ((e->pawns[BLACK] & ~FILE_A_BB) >> 9) | ((e->pawns[BLACK] & ~FILE_H_BB) >> 7);
    for (int c = 0; c < 2; c++) {
        e->king[c] = lsb(pieces(p, c, KING));
        e->kingZone[c] = kingAttacks[e->king[c]] | BIT(e->king[c]);
    }
}

/* ====================================================================== */
/*  Terms                                                                 */
/* ====================================================================== */

static void eval_material(Eval *e) {
    for (int pc = 0; pc < 12; pc++) {
        U64 b = e->pos->bb[pc];
        int c = PCOLOR(pc), t = PTYPE(pc);
        while (b) {
            int s = poplsb(&b);
            add(e, c, tableMg[pc][s], tableEg[pc][s]);
            e->phase += PHASE_WEIGHT[t];
            e->nonPawn[c] += NON_PAWN_UNITS[t];
        }
    }
}

static void eval_pawns(Eval *e, int c) {
    const Position *p = e->pos;
    int them = c ^ 1;
    U64 own = e->pawns[c], enemy = e->pawns[them];
    U64 b = own;
    while (b) {
        int s = poplsb(&b);
        int rr = RELATIVE_RANK(c, s);

        if (!(passedPawnMask[c][s] & enemy)) {
            int stop = s + PAWN_PUSH(c);
            int bonusMg = PASSED_MG[rr], bonusEg = PASSED_EG[rr];
            if (p->sq[stop] != NO_PIECE) { bonusMg /= 2; bonusEg /= 2; }   /* blockaded */
            if (rr >= 3)   /* kings: the defender should be close, the attacker too */
                bonusEg += (5 * squareDistance[e->king[them]][stop] - 2 * squareDistance[e->king[c]][stop]) * (rr - 2);
            if (pawnAttacks[them][s] & own) { bonusMg += 8; bonusEg += 12; }   /* protected */
            add(e, c, bonusMg, bonusEg);
        }
        if (!(adjacentFilesBB[SQ_FILE(s)] & own)) add(e, c, -10, -14);   /* isolated */
        if (forwardFileBB[c][s] & own) add(e, c, -8, -18);              /* doubled */
    }
}

/* mobility and king-zone pressure shared by all pieces */
static void eval_activity(Eval *e, int c, int type, U64 attacks, U64 mobilityArea) {
    const PieceActivity *a = &ACTIVITY[type];
    int mob = popcnt(attacks & mobilityArea) - a->center;
    add(e, c, mob * a->mg, mob * a->eg);
    U64 zoneHits = attacks & e->kingZone[c ^ 1];
    if (zoneHits) {
        e->kingAttackers[c]++;
        e->kingAttackWeight[c] += a->kingAttackWeight * popcnt(zoneHits);
    }
}

static void eval_pieces(Eval *e, int c) {
    const Position *p = e->pos;
    int them = c ^ 1;
    U64 mobilityArea = ~p->occ[c] & ~e->pawnCover[them];
    U64 b;

    b = pieces(p, c, KNIGHT);
    while (b) {
        int s = poplsb(&b);
        eval_activity(e, c, KNIGHT, knightAttacks[s], mobilityArea);
        /* outpost: protected by a pawn and no enemy pawn can ever attack it */
        int rr = RELATIVE_RANK(c, s);
        if (rr >= 3 && rr <= 5 && (pawnAttacks[them][s] & e->pawns[c]) &&
            !((passedPawnMask[c][s] & ~forwardFileBB[c][s]) & e->pawns[them]))
            add(e, c, 18, 8);
    }

    b = pieces(p, c, BISHOP);
    if (popcnt(b) >= 2) add(e, c, 30, 50);   /* bishop pair */
    while (b) {
        int s = poplsb(&b);
        eval_activity(e, c, BISHOP, bishop_attacks(s, p->all), mobilityArea);
    }

    b = pieces(p, c, ROOK);
    while (b) {
        int s = poplsb(&b);
        eval_activity(e, c, ROOK, rook_attacks(s, p->all), mobilityArea);
        U64 file = fileBB[SQ_FILE(s)];
        if (!(file & (e->pawns[WHITE] | e->pawns[BLACK]))) add(e, c, 25, 10);   /* open file */
        else if (!(file & e->pawns[c])) add(e, c, 12, 8);                      /* half-open */
        if (RELATIVE_RANK(c, s) == 6) add(e, c, 8, 16);                         /* 7th rank */
    }

    b = pieces(p, c, QUEEN);
    while (b) {
        int s = poplsb(&b);
        eval_activity(e, c, QUEEN, queen_attacks(s, p->all), mobilityArea);
    }
}

/* missing pawns in front of a castled king */
static void eval_pawn_shield(Eval *e, int c) {
    int k = e->king[c], kf = SQ_FILE(k), kr = RELATIVE_RANK(c, k);
    if (kr > 1 || (kf > 2 && kf < 5)) return;   /* only for a king tucked away on a wing */
    for (int f = kf - 1; f <= kf + 1; f++) {
        if (f < 0 || f > 7) continue;
        int r1 = kr + 1, r2 = kr + 2;
        int s1 = c == WHITE ? MAKE_SQ(r1, f) : MAKE_SQ(7 - r1, f);
        int s2 = c == WHITE ? MAKE_SQ(r2, f) : MAKE_SQ(7 - r2, f);
        if (e->pawns[c] & BIT(s1)) continue;
        e->mg[c] -= (e->pawns[c] & BIT(s2)) ? 8 : 18;
        if (!(fileBB[f] & e->pawns[c])) e->mg[c] -= 10;
    }
}

/* attack on the enemy king: needs two attackers and a queen to be dangerous */
static void eval_king_attack(Eval *e, int c) {
    if (e->kingAttackers[c] < 2 || !pieces(e->pos, c, QUEEN)) return;
    int w = e->kingAttackWeight[c];
    int bonus = w * w / 4;
    e->mg[c] += bonus > KING_ATTACK_MAX ? KING_ATTACK_MAX : bonus;
}

static int center_distance(int s) {
    int r = SQ_RANK(s), f = SQ_FILE(s);
    int dr = r < 4 ? 3 - r : r - 4;
    int df = f < 4 ? 3 - f : f - 4;
    return dr + df;
}

/* White-relative score adjusted for drawish material and won endgames */
static int eval_endgame(const Eval *e, int score) {
    const Position *p = e->pos;
    int strong = score > 0 ? WHITE : BLACK, weak = strong ^ 1;

    if (!e->pawns[strong]) {
        int diff = e->nonPawn[strong] - e->nonPawn[weak];
        if (diff <= 3) score /= 8;                    /* a minor piece up without pawns rarely wins */
        else if (e->nonPawn[weak] == 0 && e->nonPawn[strong] == 6 && !pieces(p, strong, BISHOP) &&
                 popcnt(pieces(p, strong, KNIGHT)) == 2)
            score /= 16;                              /* two knights cannot force mate */
    }

    /* mop-up: drive the lone king to the edge and bring our king closer */
    if (!e->pawns[weak] && e->nonPawn[weak] == 0 && e->nonPawn[strong] >= 5) {
        int wk = e->king[WHITE], bk = e->king[BLACK];
        int kingGap = abs(SQ_RANK(wk) - SQ_RANK(bk)) + abs(SQ_FILE(wk) - SQ_FILE(bk));
        int bonus = 10 * center_distance(e->king[weak]) + 6 * (14 - kingGap);
        score += strong == WHITE ? bonus : -bonus;
    }
    return score;
}

/* ====================================================================== */
/*  Entry point                                                           */
/* ====================================================================== */

int evaluate(const Position *p) {
    Eval e;
    eval_init_state(&e, p);
    eval_material(&e);
    for (int c = 0; c < 2; c++) {
        eval_pawns(&e, c);
        eval_pieces(&e, c);
        eval_pawn_shield(&e, c);
    }
    for (int c = 0; c < 2; c++) eval_king_attack(&e, c);
    e.mg[p->side] += TEMPO_BONUS;

    int phase = e.phase > 24 ? 24 : e.phase;
    int score = ((e.mg[WHITE] - e.mg[BLACK]) * phase + (e.eg[WHITE] - e.eg[BLACK]) * (24 - phase)) / 24;
    score = eval_endgame(&e, score);
    return p->side == WHITE ? score : -score;
}
