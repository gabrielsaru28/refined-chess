/*
 * Application actions.
 */
#include "app.h"
#include "levels.h"

#include <stdio.h>
#include <string.h>

Ui ui;
Thinking thinking;
HWND appWindow;

void app_init(float scale) {
    memset(&ui, 0, sizeof(ui));
    memset(&thinking, 0, sizeof(thinking));
    ui.scale = scale;
    ui.selected = -1;
    ui.drag.from = -1;
    ui.promo.from = ui.promo.to = -1;
    ui.listAutoScroll = 1;
    game_init();
}

void app_attach_window(HWND hwnd) {
    appWindow = hwnd;
    worker_init(hwnd);
}

void app_invalidate(void) {
    InvalidateRect(appWindow, NULL, FALSE);
}

/* ====================================================================== */
/*  Engine                                                                */
/* ====================================================================== */

static void cancel_engine(void) {
    worker_cancel();
    KillTimer(appWindow, TIMER_PULSE);
}

static void start_engine(int mode) {
    cancel_engine();
    thinking.rootSide = game.pos.side;
    thinking.isHint = mode == JOB_HINT;
    if (mode == JOB_PLAY) { thinking.valid = 0; thinking.pv[0] = 0; }
    JobRequest req = { mode, game.level };
    worker_start(&game.pos, req);
    if (worker_busy()) SetTimer(appWindow, TIMER_PULSE, 90, NULL);
}

static int engine_playing(void) {
    return worker_busy() && worker_mode() == JOB_PLAY;
}

void app_on_engine_info(int jobId) {
    if (!worker_is_current(jobId)) return;   /* stale message from a cancelled job */
    worker_latest_info(&thinking.info);
    thinking.valid = 1;
    thinking.evalWhite = thinking.rootSide == WHITE ? thinking.info.score : -thinking.info.score;
    thinking.evalKnown = 1;
    app_build_pv_text();
    app_invalidate();
}

void app_on_engine_done(Move m, int jobId) {
    if (!worker_is_current(jobId)) return;
    int mode = worker_mode();
    worker_finish();
    KillTimer(appWindow, TIMER_PULSE);
    if (game_is_legal(m)) {
        if (mode == JOB_PLAY) {
            thinking.lastMoveBook = worker_used_book();
            if (game.result == STATUS_ONGOING && game.pos.side != game.humanColor) app_play_move(m, 1);
        } else {
            ui.hint = m;
        }
    }
    app_invalidate();
}

void app_shutdown(void) {
    cancel_engine();
}

/* ====================================================================== */
/*  Moves                                                                 */
/* ====================================================================== */

int app_human_to_move(void) {
    return game.result == STATUS_ONGOING && game.pos.side == game.humanColor && !ui.promo.active && !engine_playing();
}

static void start_animation(Move m) {
    const Position *p = &game.pos;
    int from = MOVE_FROM(m), to = MOVE_TO(m);
    AnimPiece *a = ui.anim.pieces;
    a[0].piece = MOVE_PROMO(m) ? MAKE_PIECE(p->side, MOVE_PROMO(m)) : p->sq[from];
    a[0].from = from;
    a[0].to = to;
    ui.anim.count = 1;
    if (m & FLAG_CASTLE) {
        int kingSide = SQ_FILE(to) == 6;
        a[1].from = kingSide ? to + 1 : to - 2;
        a[1].to = kingSide ? to - 1 : to + 1;
        a[1].piece = p->sq[a[1].from];
        ui.anim.count = 2;
    }
    ui.anim.start = now_ms();
    SetTimer(appWindow, TIMER_ANIM, 12, NULL);
}

void app_on_anim_timer(void) {
    if (!ui.anim.count || now_ms() - ui.anim.start >= ANIM_MS) {
        ui.anim.count = 0;
        KillTimer(appWindow, TIMER_ANIM);
    }
    app_invalidate();
}

void app_play_move(Move m, int animate) {
    ui.anim.count = 0;
    if (animate) start_animation(m);
    if (!game_play(m)) { ui.anim.count = 0; return; }
    ui.selected = -1;
    ui.hint = NO_MOVE;
    ui.listAutoScroll = 1;

    if (game.result != STATUS_ONGOING) {
        ui.overlayOpen = 1;
    } else if (game.pos.side != game.humanColor) {
        start_engine(JOB_PLAY);
    }
    app_invalidate();
}

int app_try_human_move(int from, int to, int animate) {
    Move candidates[8];
    int n = game_moves_between(from, to, candidates);
    if (n == 0) return 0;
    if (worker_busy()) cancel_engine();   /* a hint search is running */
    if (n > 1) {                          /* promotion: let the player choose */
        ui.promo.active = 1;
        ui.promo.from = from;
        ui.promo.to = to;
        ui.selected = -1;
        return 1;
    }
    app_play_move(candidates[0], animate);
    return 1;
}

void app_choose_promotion(int pieceType) {
    ui.promo.active = 0;
    if (pieceType >= 0) {
        Move candidates[8];
        int n = game_moves_between(ui.promo.from, ui.promo.to, candidates);
        for (int i = 0; i < n; i++)
            if (MOVE_PROMO(candidates[i]) == pieceType) { app_play_move(candidates[i], 0); break; }
    }
    app_invalidate();
}

/* ====================================================================== */
/*  Commands                                                              */
/* ====================================================================== */

static void clear_move_state(void) {
    ui.selected = -1;
    ui.promo.active = 0;
    ui.hint = NO_MOVE;
    ui.anim.count = 0;
    ui.overlayOpen = 0;
    ui.listAutoScroll = 1;
    thinking.valid = 0;
    thinking.evalKnown = 0;
    thinking.lastMoveBook = 0;
    thinking.pv[0] = 0;
}

void app_new_game(void) {
    cancel_engine();
    game_reset();
    engine_new_game();
    clear_move_state();
    ui.flipped = game.humanColor == BLACK;
    ui.drag.active = 0;
    ui.listScroll = 0;
    if (game.pos.side != game.humanColor) start_engine(JOB_PLAY);
    app_invalidate();
}

void app_undo(void) {
    if (!game_can_take_back()) return;
    cancel_engine();
    game_take_back();
    clear_move_state();
    if (game.result == STATUS_ONGOING && game.pos.side != game.humanColor) start_engine(JOB_PLAY);
    app_invalidate();
}

void app_request_hint(void) {
    if (!app_human_to_move() || worker_busy()) return;
    ui.hint = NO_MOVE;
    start_engine(JOB_HINT);
    app_invalidate();
}

void app_flip(void) {
    ui.flipped ^= 1;
    app_invalidate();
}

void app_set_preferred_color(int color) {
    game.prefColor = color;
    /* switch sides right away when no game is in progress */
    int untouched = game.pos.hply == 0 || (game.pos.hply == 1 && game.humanColor == BLACK);
    if (untouched || game.result != STATUS_ONGOING) app_new_game();
    app_invalidate();
}

void app_change_level(int delta) {
    int level = game.level + delta;
    if (level >= 0 && level < NUM_LEVELS) game.level = level;
    app_invalidate();
}

void app_cancel_interaction(void) {
    ui.selected = -1;
    ui.promo.active = 0;
    ui.overlayOpen = 0;
    app_invalidate();
}

/* ====================================================================== */
/*  Principal variation text                                              */
/* ====================================================================== */

#define PV_MAX_MOVES 14

void app_build_pv_text(void) {
    static Position tmp;   /* large: kept off the stack */
    tmp = game.pos;
    wchar_t buf[512];
    int n = 0;
    buf[0] = 0;
    for (int i = 0; i < thinking.info.pvlen && i < PV_MAX_MOVES; i++) {
        Move m = thinking.info.pv[i];
        Move list[MAX_MOVES];
        int nl = gen_legal(&tmp, list), ok = 0;
        for (int k = 0; k < nl; k++) if (list[k] == m) ok = 1;
        if (!ok) break;   /* the PV may be stale or cut by a hash collision */
        char san[16];
        move_to_san(&tmp, m, san);
        if (n > 440) break;
        if (tmp.side == WHITE) n += swprintf(buf + n, 512 - n, L"%d.", tmp.fullmove);
        else if (i == 0) n += swprintf(buf + n, 512 - n, L"%d…", tmp.fullmove);
        n += swprintf(buf + n, 512 - n, L"%hs ", san);
        make_move(&tmp, m);
    }
    wcscpy(thinking.pv, buf);
}
