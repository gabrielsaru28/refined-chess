/*
 * Application state and actions: ties the game, the engine worker and the UI together.
 */
#ifndef REFINED_APP_H
#define REFINED_APP_H

#include "game.h"
#include "worker.h"

#include <wchar.h>

#define TIMER_ANIM   1    /* drives move animations */
#define TIMER_PULSE  2    /* repaints the "thinking" indicator */
#define ANIM_MS      170.0

typedef struct { int piece, from, to; } AnimPiece;

/* interaction state of the board and panel */
typedef struct {
    float scale;                  /* DPI scale, 1.0 = 96 dpi */
    int flipped;                  /* board seen from Black's side */
    int selected;                 /* selected square or -1 */
    struct {
        int active, moved;        /* mouse is down on a piece / has moved far enough to drag */
        int from, x, y;
        int wasSelected;          /* the piece was already selected when pressed */
    } drag;
    struct { int active, from, to; } promo;   /* promotion picker */
    Move hint;
    int overlayOpen;              /* game-over card */
    int hoverButton;
    int listScroll, listAutoScroll;
    struct {
        AnimPiece pieces[2];      /* a castling move animates the rook too */
        int count;
        int64_t start;
    } anim;
} Ui;

/* what the panel shows about the engine's thinking */
typedef struct {
    int valid;                    /* info holds a finished iteration */
    int rootSide;                 /* side to move when the search started */
    int isHint;
    IterInfo info;
    wchar_t pv[512];              /* principal variation in SAN */
    int evalWhite, evalKnown;     /* evaluation from White's view */
    int lastMoveBook;             /* the engine's last move came from the book */
} Thinking;

extern Ui ui;
extern Thinking thinking;
extern HWND appWindow;

void app_init(float scale);           /* UI state and a new game; call before creating the window */
void app_attach_window(HWND hwnd);    /* once the window exists */
void app_invalidate(void);

int  app_human_to_move(void);
void app_new_game(void);
void app_play_move(Move m, int animate);
int  app_try_human_move(int from, int to, int animate);   /* 1 if a move was made or the picker opened */
void app_choose_promotion(int pieceType);                 /* pieceType < 0 cancels */
void app_undo(void);
void app_request_hint(void);
void app_flip(void);
void app_set_preferred_color(int color);
void app_change_level(int delta);
void app_cancel_interaction(void);                        /* Esc / right click */

/* engine worker messages */
void app_on_engine_info(int jobId);
void app_on_engine_done(Move m, int jobId);
void app_on_anim_timer(void);
void app_shutdown(void);

/* rebuilds thinking.pv from thinking.info */
void app_build_pv_text(void);

#endif
