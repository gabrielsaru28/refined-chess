/*
 * Game-ending rules: checkmate, stalemate and the draw rules.
 */
#include "bitboard.h"
#include "position.h"

int insufficient_material(const Position *p) {
    if (pieces_both(p, PAWN) | pieces_both(p, ROOK) | pieces_both(p, QUEEN)) return 0;
    int knights = popcnt(pieces_both(p, KNIGHT));
    U64 bishops = pieces_both(p, BISHOP);
    if (knights + popcnt(bishops) <= 1) return 1;               /* K vs K, K+minor vs K */
    if (knights == 0 && (!(bishops & LIGHT_SQUARES_BB) || !(bishops & DARK_SQUARES_BB)))
        return 1;                                               /* bishops all on one colour */
    return 0;
}

int game_status(Position *p) {
    Move list[MAX_MOVES];
    if (gen_legal(p, list) == 0) return in_check(p, p->side) ? STATUS_CHECKMATE : STATUS_STALEMATE;
    if (insufficient_material(p)) return STATUS_DRAW_MATERIAL;
    if (p->halfmove >= 100) return STATUS_DRAW_FIFTY;
    if (repetition_count(p) >= 2) return STATUS_DRAW_REPETITION;
    return STATUS_ONGOING;
}
