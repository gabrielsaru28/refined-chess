/*
 * Alpha-beta search.
 *
 *   iterative deepening with aspiration windows
 *   principal variation search (negamax) with a transposition table
 *   pruning: mate distance, reverse futility, null move, razoring,
 *            late-move pruning, futility pruning, bad-capture pruning
 *   late-move reductions, internal iterative reduction, check extension
 *   move ordering: hash move, SEE + MVV/LVA, killers, counter-move, history
 *   quiescence search over captures (all evasions when in check)
 */
#include "search.h"
#include "movegen.h"
#include "position.h"
#include "tt.h"

#include <math.h>
#include <string.h>

/* ====================================================================== */
/*  State                                                                 */
/* ====================================================================== */

/* per-search bookkeeping */
static struct {
    const SearchLimits *limits;
    U64 nodes;
    int seldepth;
    int stopped;
    int rootDepth;
    int rootSide;
    int noise;
    int contempt;
    int64_t startTime;
    int64_t hardLimit;      /* ms, 0 = none */
} st;

/* move-ordering heuristics, kept between searches of one game */
static int history[2][64][64];
static Move killers[MAX_PLY][2];
static Move counterMove[64][64];

/* triangular principal-variation table */
static Move pvTable[MAX_PLY][MAX_PLY];
static int pvLength[MAX_PLY];

static int staticEvalAt[MAX_PLY];
static int lmrTable[64][64];

void search_init(void) {
    for (int d = 0; d < 64; d++)
        for (int m = 0; m < 64; m++)
            lmrTable[d][m] = (d == 0 || m == 0) ? 0 : (int)(0.75 + log((double)d) * log((double)m) / 2.25);
}

void search_clear_heuristics(void) {
    memset(history, 0, sizeof(history));
    memset(killers, 0, sizeof(killers));
    memset(counterMove, 0, sizeof(counterMove));
}

/* ====================================================================== */
/*  Helpers                                                               */
/* ====================================================================== */

/* static evaluation with deterministic noise for the weaker levels */
static inline int eval_noisy(const Position *p) {
    int e = evaluate(p);
    if (st.noise) {
        U64 h = p->key * 0x9E3779B97F4A7C15ULL;
        h ^= h >> 29;
        e += (int)(h % (U64)(2 * st.noise + 1)) - st.noise;
    }
    return e;
}

/* draws are slightly bad for the engine and slightly good for its opponent */
static inline int draw_score(const Position *p) {
    return p->side == st.rootSide ? -st.contempt : st.contempt;
}

static inline void check_time(void) {
    if ((st.nodes & 2047) == 0 && st.rootDepth > 1) {
        if (st.limits->stop && *st.limits->stop) st.stopped = 1;
        if (st.hardLimit && now_ms() - st.startTime >= st.hardLimit) st.stopped = 1;
    }
}

static inline Move previous_move(const Position *p) {
    return p->hply > 0 ? p->hist[p->hply - 1].move : NO_MOVE;
}

static inline void update_pv(int ply, Move m) {
    pvTable[ply][ply] = m;
    for (int j = ply + 1; j < pvLength[ply + 1]; j++) pvTable[ply][j] = pvTable[ply + 1][j];
    pvLength[ply] = pvLength[ply + 1] > ply + 1 ? pvLength[ply + 1] : ply + 1;
}

/* ====================================================================== */
/*  Move ordering                                                         */
/* ====================================================================== */

enum {
    ORDER_HASH_MOVE     = 3000000,
    ORDER_GOOD_CAPTURE  = 2000000,
    ORDER_QUEEN_PROMO   = 1900000,
    ORDER_KILLER_1      = 900000,
    ORDER_KILLER_2      = 800000,
    ORDER_COUNTER_MOVE  = 700000,
    ORDER_BAD_CAPTURE   = -1000000,
    ORDER_UNDER_PROMO   = -2000000
};

static void score_moves(const Position *p, const Move *moves, int *scores, int n, Move hashMove, int ply) {
    Move prev = previous_move(p);
    Move counter = prev ? counterMove[MOVE_FROM(prev)][MOVE_TO(prev)] : NO_MOVE;
    for (int i = 0; i < n; i++) {
        Move m = moves[i];
        int from = MOVE_FROM(m), to = MOVE_TO(m);
        if (m == hashMove) {
            scores[i] = ORDER_HASH_MOVE;
        } else if (is_capture(p, m)) {
            int victim = (m & FLAG_EP) ? PAWN : PTYPE(p->sq[to]);
            int attacker = PTYPE(p->sq[from]);
            int mvvLva = SEE_VALUE[victim] * 16 - attacker;
            if (SEE_VALUE[victim] >= SEE_VALUE[attacker] || see(p, m) >= 0)
                scores[i] = ORDER_GOOD_CAPTURE + mvvLva + (MOVE_PROMO(m) == QUEEN ? 10000 : 0);
            else
                scores[i] = ORDER_BAD_CAPTURE + mvvLva;
        } else if (MOVE_PROMO(m)) {
            scores[i] = MOVE_PROMO(m) == QUEEN ? ORDER_QUEEN_PROMO : ORDER_UNDER_PROMO + MOVE_PROMO(m);
        } else if (m == killers[ply][0]) {
            scores[i] = ORDER_KILLER_1;
        } else if (m == killers[ply][1]) {
            scores[i] = ORDER_KILLER_2;
        } else if (m == counter) {
            scores[i] = ORDER_COUNTER_MOVE;
        } else {
            scores[i] = history[p->side][from][to];
        }
    }
}

/* selection sort step: bring the best remaining move to index i */
static inline Move pick_move(Move *moves, int *scores, int n, int i) {
    int best = i;
    for (int j = i + 1; j < n; j++)
        if (scores[j] > scores[best]) best = j;
    if (best != i) {
        Move tm = moves[i]; moves[i] = moves[best]; moves[best] = tm;
        int ts = scores[i]; scores[i] = scores[best]; scores[best] = ts;
    }
    return moves[i];
}

/* history with gravity: entries saturate around +-16384 */
static inline void update_history(int side, Move m, int bonus) {
    int *h = &history[side][MOVE_FROM(m)][MOVE_TO(m)];
    *h += bonus - *h * (bonus < 0 ? -bonus : bonus) / 16384;
}

/* a quiet move caused a beta cutoff: reward it, punish the quiets tried before it */
static void update_quiet_stats(const Position *p, Move m, int depth, int ply, const Move *quiets, int nQuiets) {
    if (killers[ply][0] != m) { killers[ply][1] = killers[ply][0]; killers[ply][0] = m; }
    int bonus = depth * depth * 16;
    if (bonus > 1600) bonus = 1600;
    update_history(p->side, m, bonus);
    for (int q = 0; q < nQuiets; q++) update_history(p->side, quiets[q], -bonus);
    Move prev = previous_move(p);
    if (prev) counterMove[MOVE_FROM(prev)][MOVE_TO(prev)] = m;
}

/* ====================================================================== */
/*  Quiescence search                                                     */
/* ====================================================================== */

#define DELTA_MARGIN 200

static int qsearch(Position *p, int alpha, int beta, int ply) {
    st.nodes++;
    check_time();
    if (st.stopped) return 0;
    pvLength[ply] = ply;
    if (ply > st.seldepth) st.seldepth = ply;
    if (ply >= MAX_PLY - 1) return eval_noisy(p);
    if (insufficient_material(p)) return draw_score(p);

    int inCheck = in_check(p, p->side);
    int best, standPat = 0;
    if (!inCheck) {
        standPat = eval_noisy(p);         /* the side to move may decline all captures */
        if (standPat >= beta) return standPat;
        if (standPat > alpha) alpha = standPat;
        best = standPat;
    } else {
        best = -MATE_SCORE + ply;         /* in check: every evasion is searched */
    }

    Move moves[MAX_MOVES];
    int scores[MAX_MOVES];
    int n = gen_pseudo_moves(p, moves, !inCheck);
    score_moves(p, moves, scores, n, NO_MOVE, ply);
    int legal = 0;

    for (int i = 0; i < n; i++) {
        Move m = pick_move(moves, scores, n, i);
        if (!inCheck) {
            if (scores[i] < 0 && !MOVE_PROMO(m)) break;   /* the rest lose material */
            int to = MOVE_TO(m);
            int victim = (m & FLAG_EP) ? PAWN : (p->sq[to] != NO_PIECE ? PTYPE(p->sq[to]) : PAWN);
            if (!MOVE_PROMO(m) && standPat + SEE_VALUE[victim] + DELTA_MARGIN < alpha) continue;   /* delta pruning */
        }
        if (!make_move(p, m)) continue;
        legal++;
        int score = -qsearch(p, -beta, -alpha, ply + 1);
        unmake_move(p);
        if (st.stopped) return 0;
        if (score > best) {
            best = score;
            if (score > alpha) {
                alpha = score;
                update_pv(ply, m);
                if (score >= beta) break;
            }
        }
    }
    if (inCheck && legal == 0) return -MATE_SCORE + ply;
    return best;
}

/* ====================================================================== */
/*  Main search                                                           */
/* ====================================================================== */

/* late-move reduction for a quiet move */
static int lmr_reduction(const Position *p, Move m, int depth, int moveNumber, int ply, int pvNode, int improving) {
    int r = lmrTable[depth < 64 ? depth : 63][moveNumber < 64 ? moveNumber : 63];
    if (!pvNode) r++;
    if (!improving) r++;
    if (m == killers[ply][0] || m == killers[ply][1]) r--;
    r -= history[p->side ^ 1][MOVE_FROM(m)][MOVE_TO(m)] / 6000;   /* called after make_move */
    if (r < 0) r = 0;
    int maxR = depth - 2 > 0 ? depth - 2 : 0;                    /* never drop into qsearch */
    return r > maxR ? maxR : r;
}

static int negamax(Position *p, int alpha, int beta, int depth, int ply, int allowNull) {
    int pvNode = beta - alpha > 1;
    int rootNode = ply == 0;

    pvLength[ply] = ply;
    int inCheck = in_check(p, p->side);
    if (inCheck && depth < MAX_PLY / 2) depth++;   /* check extension */
    if (depth <= 0) return qsearch(p, alpha, beta, ply);

    st.nodes++;
    check_time();
    if (st.stopped) return 0;
    if (ply > st.seldepth) st.seldepth = ply;

    if (!rootNode) {
        if (p->halfmove >= 100 || repetition_count(p) > 0 || insufficient_material(p)) return draw_score(p);
        if (ply >= MAX_PLY - 1) return eval_noisy(p);
        /* mate distance pruning: no line can beat a mate already found closer to the root */
        int a = alpha > -MATE_SCORE + ply ? alpha : -MATE_SCORE + ply;
        int b = beta < MATE_SCORE - ply - 1 ? beta : MATE_SCORE - ply - 1;
        if (a >= b) return a;
    }

    /* transposition table */
    Move hashMove = NO_MOVE;
    TTEntry *e = tt_probe(p->key);
    if (e) {
        hashMove = e->move;
        if (!pvNode && e->depth >= depth) {
            int ts = score_from_tt(e->score, ply);
            int bound = TT_BOUND(e);
            if (bound == BOUND_EXACT || (bound == BOUND_LOWER && ts >= beta) || (bound == BOUND_UPPER && ts <= alpha))
                return ts;
        }
    }

    int staticEval = inCheck ? -INF_SCORE : eval_noisy(p);
    staticEvalAt[ply] = staticEval;
    int improving = !inCheck && ply >= 2 && staticEval > staticEvalAt[ply - 2];

    /* whole-node pruning */
    if (!pvNode && !inCheck) {
        /* reverse futility: far above beta, a quiet move will not lose it all */
        if (depth <= 7 && staticEval - (80 - 20 * improving) * depth >= beta && beta > -MATE_BOUND && beta < MATE_BOUND)
            return staticEval;

        /* null move: if passing still beats beta, a real move will too */
        if (allowNull && depth >= 3 && staticEval >= beta && has_non_pawn_material(p, p->side) && beta < MATE_BOUND) {
            int extra = (staticEval - beta) / 200;
            int R = 3 + depth / 4 + (extra > 3 ? 3 : extra);
            make_null_move(p);
            int s = -negamax(p, -beta, -beta + 1, depth - 1 - R, ply + 1, 0);
            unmake_null_move(p);
            if (st.stopped) return 0;
            if (s >= beta) return s >= MATE_BOUND ? beta : s;
        }

        /* razoring: hopeless at low depth unless a capture saves it */
        if (depth <= 2 && staticEval + 250 * depth < alpha) {
            int s = qsearch(p, alpha, alpha + 1, ply);
            if (st.stopped) return 0;
            if (s <= alpha) return s;
        }
    }

    /* internal iterative reduction: no hash move, so this node is probably not critical */
    if (depth >= 5 && hashMove == NO_MOVE) depth--;

    Move moves[MAX_MOVES];
    int scores[MAX_MOVES];
    int n = gen_pseudo_moves(p, moves, 0);
    score_moves(p, moves, scores, n, hashMove, ply);

    Move quietsTried[MAX_MOVES];
    int nQuiets = 0;
    int legal = 0;
    int bestScore = -INF_SCORE;
    Move bestMove = NO_MOVE;
    int origAlpha = alpha;

    for (int i = 0; i < n; i++) {
        Move m = pick_move(moves, scores, n, i);
        int capture = is_capture(p, m);
        int quiet = !capture && !MOVE_PROMO(m);

        if (!make_move(p, m)) continue;
        legal++;
        int givesCheck = in_check(p, p->side);
        int prunable = !rootNode && !inCheck && !givesCheck && bestScore > -MATE_BOUND;

        /* move-count and futility pruning of quiet moves */
        if (prunable && quiet && legal > 1 && depth <= 6) {
            if (nQuiets >= (3 + depth * depth) / (2 - improving) || staticEval + 90 + 90 * depth <= alpha) {
                unmake_move(p);
                continue;
            }
        }
        /* clearly losing captures at low depth (SEE needs the position before the move) */
        if (prunable && capture && depth <= 3 && scores[i] < 0) {
            unmake_move(p);
            if (see(p, m) < -100 * depth) continue;
            make_move(p, m);
        }

        int newDepth = depth - 1;
        int score;
        if (legal == 1) {
            score = -negamax(p, -beta, -alpha, newDepth, ply + 1, 1);
        } else {
            int R = 0;
            if (depth >= 3 && quiet && !inCheck && !givesCheck && legal > (pvNode ? 3 : 2))
                R = lmr_reduction(p, m, depth, legal, ply, pvNode, improving);
            /* zero-window search (reduced), re-searched at full depth / full window if it surprises */
            score = -negamax(p, -alpha - 1, -alpha, newDepth - R, ply + 1, 1);
            if (score > alpha && R > 0)
                score = -negamax(p, -alpha - 1, -alpha, newDepth, ply + 1, 1);
            if (score > alpha && score < beta)
                score = -negamax(p, -beta, -alpha, newDepth, ply + 1, 1);
        }
        unmake_move(p);
        if (st.stopped) return 0;

        if (score > bestScore) {
            bestScore = score;
            bestMove = m;
            if (score > alpha) {
                alpha = score;
                update_pv(ply, m);
                if (score >= beta) {
                    if (quiet) update_quiet_stats(p, m, depth, ply, quietsTried, nQuiets);
                    break;
                }
            }
        }
        if (quiet && nQuiets < MAX_MOVES) quietsTried[nQuiets++] = m;
    }

    if (legal == 0) return inCheck ? -MATE_SCORE + ply : 0;   /* checkmate or stalemate */

    int bound = bestScore >= beta ? BOUND_LOWER : (bestScore > origAlpha ? BOUND_EXACT : BOUND_UPPER);
    tt_store(p->key, bestMove, bestScore, depth, bound, ply);
    return bestScore;
}

/* ====================================================================== */
/*  Iterative deepening                                                   */
/* ====================================================================== */

#define ASPIRATION_DEPTH  5
#define ASPIRATION_WINDOW 25

/* searches one depth with a window around the previous score, widening on failure */
static int aspiration_search(Position *pos, int depth, int prevScore, Move *best) {
    int window = ASPIRATION_WINDOW;
    int alpha = -INF_SCORE, beta = INF_SCORE;
    if (depth >= ASPIRATION_DEPTH) {
        alpha = prevScore - window;
        beta = prevScore + window;
    }
    for (;;) {
        int score = negamax(pos, alpha, beta, depth, 0, 0);
        if (st.stopped) return score;
        if (score <= alpha) {
            beta = (alpha + beta) / 2;
            alpha = score - window > -INF_SCORE ? score - window : -INF_SCORE;
        } else if (score >= beta) {
            if (pvLength[0] > 0) *best = pvTable[0][0];
            beta = score + window < INF_SCORE ? score + window : INF_SCORE;
        } else {
            return score;
        }
        window += window / 2 + 10;
        if (window > 1000) { alpha = -INF_SCORE; beta = INF_SCORE; }
    }
}

static void prepare_search(const Position *root, const SearchLimits *lim) {
    memset(&st, 0, sizeof(st));
    st.limits = lim;
    st.startTime = now_ms();
    st.hardLimit = lim->time_ms;
    st.rootSide = root->side;
    st.noise = lim->noise;
    st.contempt = lim->contempt;
    tt_new_search();
    memset(killers, 0, sizeof(killers));
    for (int s = 0; s < 2; s++)          /* old history still helps, but less */
        for (int a = 0; a < 64; a++)
            for (int b = 0; b < 64; b++) history[s][a][b] /= 2;
}

static void record_iteration(IterInfo *info, int depth, int score, Move best) {
    info->depth = depth;
    info->seldepth = st.seldepth;
    info->score = score;
    info->nodes = st.nodes;
    info->time_ms = (int)(now_ms() - st.startTime);
    info->pvlen = pvLength[0];
    for (int i = 0; i < pvLength[0]; i++) info->pv[i] = pvTable[0][i];
    if (info->pvlen == 0) { info->pv[0] = best; info->pvlen = 1; }
}

Move search_best_move(Position *root, const SearchLimits *lim, IterInfo *result) {
    static Position pos;   /* large: kept off the stack */
    pos = *root;
    prepare_search(&pos, lim);

    Move legalMoves[MAX_MOVES];
    int nLegal = gen_legal(&pos, legalMoves);
    IterInfo info;
    memset(&info, 0, sizeof(info));
    if (nLegal == 0) {
        if (result) *result = info;
        return NO_MOVE;
    }
    Move best = legalMoves[0];
    info.pv[0] = best;
    info.pvlen = 1;

    int maxDepth = lim->max_depth > 0 ? lim->max_depth : MAX_PLY - 8;
    if (maxDepth > MAX_PLY - 8) maxDepth = MAX_PLY - 8;
    if (nLegal == 1 && st.hardLimit > 250) st.hardLimit = 250;   /* forced move: answer quickly */

    int prevScore = 0;
    for (st.rootDepth = 1; st.rootDepth <= maxDepth; st.rootDepth++) {
        st.seldepth = 0;
        int score = aspiration_search(&pos, st.rootDepth, prevScore, &best);

        if (st.stopped) {
            /* a move that completed a full search during this iteration is still usable */
            if (pvLength[0] > 0 && pvTable[0][0] != NO_MOVE) best = pvTable[0][0];
            break;
        }

        prevScore = score;
        best = pvTable[0][0];
        record_iteration(&info, st.rootDepth, score, best);
        if (lim->on_iter) lim->on_iter(lim->ctx, &info);

        /* soft time limit: another iteration would likely not finish */
        if (st.hardLimit && now_ms() - st.startTime > st.hardLimit * 55 / 100) break;
        if (lim->stop && *lim->stop) break;
        /* a mate was found within the searched depth */
        if (score >= MATE_BOUND && MATE_SCORE - score <= st.rootDepth) break;
        if (score <= -MATE_BOUND && MATE_SCORE + score <= st.rootDepth) break;
    }

    /* safety: make sure the returned move is legal */
    int ok = 0;
    for (int i = 0; i < nLegal; i++) if (legalMoves[i] == best) ok = 1;
    if (!ok) best = legalMoves[0];

    info.nodes = st.nodes;
    info.time_ms = (int)(now_ms() - st.startTime);
    if (info.pvlen == 0 || info.pv[0] != best) { info.pv[0] = best; info.pvlen = 1; }
    if (result) *result = info;
    return best;
}
