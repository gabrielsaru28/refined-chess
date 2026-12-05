/*
 * Playing strength levels.
 */
#include "levels.h"

#include <string.h>

const Level LEVELS[] = {
    /* name            depth  time   noise contempt book delay */
    { "Beginner",      1,     0,     220,  0,       0,   600 },
    { "Casual",        2,     0,     110,  0,       0,   600 },
    { "Intermediate",  4,     0,     40,   0,       1,   500 },
    { "Advanced",      6,     1000,  0,    20,      1,   400 },
    { "Expert",        0,     2000,  0,    20,      1,   400 },
    { "Master",        0,     4000,  0,    20,      1,   400 },
    { "Grandmaster",   0,     10000, 0,    20,      1,   400 },
};
const int NUM_LEVELS = (int)(sizeof(LEVELS) / sizeof(LEVELS[0]));

void level_search_limits(int level, SearchLimits *lim) {
    const Level *lv = &LEVELS[level];
    memset(lim, 0, sizeof(*lim));
    lim->max_depth = lv->depth;
    lim->time_ms = lv->time_ms;
    lim->noise = lv->noise;
    lim->contempt = lv->contempt;
}
