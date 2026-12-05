/*
 * Move generation and static exchange evaluation (internal).
 */
#ifndef REFINED_MOVEGEN_H
#define REFINED_MOVEGEN_H

#include "engine.h"

/* Pseudo-legal moves (may leave the king in check; make_move rejects those).
 * With captures_only, generates captures and queen promotions only. */
int gen_pseudo_moves(const Position *p, Move *list, int captures_only);

/* piece values used by SEE and capture ordering */
extern const int SEE_VALUE[6];

/* static exchange evaluation: material outcome of the capture sequence started by m */
int see(const Position *p, Move m);

#endif
