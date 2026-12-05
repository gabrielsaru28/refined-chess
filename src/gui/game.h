/*
 * The game being played: position, move record and result. No UI code.
 */
#ifndef REFINED_GAME_H
#define REFINED_GAME_H

#include "engine.h"

/* extra result beside STATUS_*: the history buffer is full */
#define STATUS_MOVE_LIMIT 100

typedef struct {
    Position pos;
    char san[MAX_HIST][16];   /* SAN of every move played, indexed by ply */
    int humanColor;           /* side the human plays in this game */
    int prefColor;            /* side chosen for the next game */
    int level;                /* index into LEVELS */
    int result;               /* STATUS_* or STATUS_MOVE_LIMIT */
} Game;

extern Game game;

void game_init(void);                         /* start position, default level, human plays White */
void game_reset(void);                        /* new game with the preferred colour */
int  game_play(Move m);                       /* returns 0 if the move is illegal */
int  game_can_take_back(void);
void game_take_back(void);                    /* undoes moves until it is the human's turn again */
int  game_moves_between(int from, int to, Move *out);   /* legal moves from -> to (several = promotion) */
int  game_is_legal(Move m);
Move game_last_move(void);

#endif
