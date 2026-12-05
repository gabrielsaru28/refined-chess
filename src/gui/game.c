/*
 * The game being played.
 */
#include "game.h"
#include "levels.h"

#include <string.h>

Game game;

static void update_result(void) {
    /* leave room for the search's own make/unmake on top of the game history */
    if (game.pos.hply >= MAX_HIST - MAX_PLY - 16) game.result = STATUS_MOVE_LIMIT;
    else game.result = game_status(&game.pos);
}

void game_init(void) {
    game.prefColor = WHITE;
    game.level = DEFAULT_LEVEL;
    game_reset();
}

void game_reset(void) {
    pos_set_fen(&game.pos, START_FEN);
    game.humanColor = game.prefColor;
    game.result = STATUS_ONGOING;
}

int game_play(Move m) {
    char san[16];
    move_to_san(&game.pos, m, san);   /* SAN depends on the position before the move */
    if (!make_move(&game.pos, m)) return 0;
    strcpy(game.san[game.pos.hply - 1], san);
    update_result();
    return 1;
}

int game_can_take_back(void) {
    if (game.pos.hply == 0) return 0;
    if (game.humanColor == BLACK && game.pos.hply <= 1) return 0;   /* only the engine's first move */
    return 1;
}

void game_take_back(void) {
    if (!game_can_take_back()) return;
    do { unmake_move(&game.pos); } while (game.pos.hply > 0 && game.pos.side != game.humanColor);
    update_result();
}

int game_moves_between(int from, int to, Move *out) {
    Move list[MAX_MOVES];
    int n = gen_legal(&game.pos, list), k = 0;
    for (int i = 0; i < n; i++)
        if (MOVE_FROM(list[i]) == from && MOVE_TO(list[i]) == to) out[k++] = list[i];
    return k;
}

int game_is_legal(Move m) {
    Move list[MAX_MOVES];
    int n = gen_legal(&game.pos, list);
    for (int i = 0; i < n; i++) if (list[i] == m) return 1;
    return 0;
}

Move game_last_move(void) {
    return game.pos.hply > 0 ? game.pos.hist[game.pos.hply - 1].move : NO_MOVE;
}
