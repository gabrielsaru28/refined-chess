/*
 * Playing strength levels, shared by the GUI and the command-line tool.
 */
#ifndef REFINED_LEVELS_H
#define REFINED_LEVELS_H

#include "engine.h"

typedef struct {
    const char *name;
    int depth;          /* fixed search depth, 0 = limited by time */
    int time_ms;        /* time per move, 0 = limited by depth */
    int noise;          /* evaluation noise in centipawns: makes weak levels err like humans */
    int contempt;       /* how much the engine avoids draws */
    int book;           /* plays from the opening book */
    int min_delay_ms;   /* GUI: shortest time a move takes, so replies do not feel instant */
} Level;

extern const Level LEVELS[];
extern const int NUM_LEVELS;

#define DEFAULT_LEVEL  5    /* Master */
#define BOOK_MAX_PLY   30   /* the book is only consulted this early in a game */

/* fills the search limits for a level (stop flag and callbacks are left empty) */
void level_search_limits(int level, SearchLimits *lim);

#endif
