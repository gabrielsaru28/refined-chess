/*
 * Search internals. The search_best_move() entry point is in engine.h.
 */
#ifndef REFINED_SEARCH_H
#define REFINED_SEARCH_H

void search_init(void);              /* precomputes the reduction table */
void search_clear_heuristics(void);  /* forgets history, killers and counter-moves */

#endif
