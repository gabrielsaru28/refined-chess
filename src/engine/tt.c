/*
 * Transposition table storage and replacement policy.
 */
#include "tt.h"

#include <stdlib.h>
#include <string.h>

#define TT_ENTRIES_DEFAULT ((size_t)1 << 22)   /* 64 MB with 16-byte entries */
#define TT_ENTRIES_MIN     ((size_t)1 << 16)

static TTEntry *table = NULL;
static U64 indexMask = 0;
static uint8_t age = 0;

void tt_clear(void) {
    if (!table) {
        /* fall back to smaller sizes if memory is tight */
        size_t entries = TT_ENTRIES_DEFAULT;
        while (!table && entries >= TT_ENTRIES_MIN) {
            table = (TTEntry *)calloc(entries, sizeof(TTEntry));
            if (!table) entries >>= 1;
        }
        indexMask = table ? entries - 1 : 0;
    } else {
        memset(table, 0, (indexMask + 1) * sizeof(TTEntry));
    }
    age = 0;
}

void tt_new_search(void) {
    age = (uint8_t)((age + 1) & 63);
}

TTEntry *tt_probe(U64 key) {
    if (!table) return NULL;
    TTEntry *e = &table[key & indexMask];
    return e->key == key ? e : NULL;
}

void tt_store(U64 key, Move m, int score, int depth, int bound, int ply) {
    if (!table) return;
    TTEntry *e = &table[key & indexMask];
    int sameKey = e->key == key;
    if (sameKey && m == NO_MOVE) m = e->move;   /* keep the known best move */

    /* replace different positions, exact scores, deep enough results and stale entries */
    if (!sameKey || bound == BOUND_EXACT || depth >= e->depth - 2 || (e->flags >> 2) != age) {
        e->key = key;
        e->move = m;
        e->score = (int16_t)score_to_tt(score, ply);
        e->depth = (int8_t)(depth < 0 ? 0 : (depth > 127 ? 127 : depth));
        e->flags = (uint8_t)(bound | (age << 2));
    }
}
