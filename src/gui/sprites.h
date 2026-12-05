/*
 * Piece images rendered at runtime from the Segoe UI Symbol chess glyphs.
 */
#ifndef REFINED_SPRITES_H
#define REFINED_SPRITES_H

#include "canvas.h"

/* a full set is indexed by piece (MAKE_PIECE(color, type)) */
typedef Sprite PieceSet[12];

void build_piece_set(PieceSet set, int size, int with_shadow);
void free_piece_set(PieceSet set);

#endif
