/*
 * Position internals shared inside the engine.
 */
#ifndef REFINED_POSITION_H
#define REFINED_POSITION_H

#include "engine.h"

void zobrist_init(void);

/* is square s attacked by any piece of colour `by`? */
int is_attacked(const Position *p, int s, int by);

/* passing move used by null-move pruning */
void make_null_move(Position *p);
void unmake_null_move(Position *p);

/* earlier occurrences of the current position since the last irreversible move */
int repetition_count(const Position *p);

/* does the side have any piece other than pawns and the king? */
int has_non_pawn_material(const Position *p, int side);

#endif
