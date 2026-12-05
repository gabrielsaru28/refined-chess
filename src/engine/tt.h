/*
 * Transposition table (internal): one always-probed slot per hash index.
 */
#ifndef REFINED_TT_H
#define REFINED_TT_H

#include "engine.h"

enum { BOUND_NONE = 0, BOUND_UPPER = 1, BOUND_LOWER = 2, BOUND_EXACT = 3 };

typedef struct {
    U64 key;
    Move move;
    int16_t score;     /* mate scores stored relative to this node */
    int8_t depth;
    uint8_t flags;     /* bound (2 bits) | age << 2 */
} TTEntry;

#define TT_BOUND(e) ((e)->flags & 3)

void     tt_clear(void);          /* allocates on first use (64 MB), then zeroes */
void     tt_new_search(void);     /* ages entries so stale ones get replaced first */
TTEntry *tt_probe(U64 key);       /* NULL on a miss */
void     tt_store(U64 key, Move m, int score, int depth, int bound, int ply);

/* convert mate scores between "from the root" and "from this node" */
static inline int score_to_tt(int s, int ply) {
    if (s >= MATE_BOUND) return s + ply;
    if (s <= -MATE_BOUND) return s - ply;
    return s;
}
static inline int score_from_tt(int s, int ply) {
    if (s >= MATE_BOUND) return s - ply;
    if (s <= -MATE_BOUND) return s + ply;
    return s;
}

#endif
