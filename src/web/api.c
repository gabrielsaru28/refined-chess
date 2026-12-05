/*
 * WebAssembly interface for the browser version.
 *
 * The page loads this module twice:
 *   - on the main thread for the game rules (legal moves, SAN, game status), and
 *   - in a Web Worker for the search, so the page stays responsive while the engine thinks.
 * The rules instance never allocates the 64 MB transposition table.
 */
#include "engine.h"
#include "bitboard.h"
#include "eval.h"
#include "levels.h"
#include "position.h"
#include "search.h"

#include <emscripten/emscripten.h>
#include <stdio.h>
#include <string.h>

#define KEEP EMSCRIPTEN_KEEPALIVE

/* plies kept free for the search on top of the game history */
#define HISTORY_LIMIT (MAX_HIST - MAX_PLY - 16)

/* result beside STATUS_*: the game history is full */
#define STATUS_MOVE_LIMIT 100

static Position game;
static char sanList[MAX_HIST][16];
static Move legal[MAX_MOVES];
static int legalCount;
static char textBuf[4096];

static void refresh_legal(void) { legalCount = gen_legal(&game, legal); }

/* ====================================================================== */
/*  Rules instance                                                        */
/* ====================================================================== */

KEEP void w_init_rules(void) {
    bitboard_init();
    zobrist_init();
    pos_set_fen(&game, START_FEN);
    refresh_legal();
}

KEEP void w_new_game(void) {
    pos_set_fen(&game, START_FEN);
    refresh_legal();
}

KEEP int w_legal_count(void) { return legalCount; }
KEEP int w_legal_at(int i) { return i >= 0 && i < legalCount ? legal[i] : NO_MOVE; }

/* plays a legal move; returns 0 if it is not legal here */
KEEP int w_play(int m) {
    int ok = 0;
    for (int i = 0; i < legalCount; i++) if (legal[i] == m) ok = 1;
    if (!ok || game.hply >= HISTORY_LIMIT) return 0;
    char san[16];
    move_to_san(&game, m, san);
    if (!make_move(&game, m)) return 0;
    strcpy(sanList[game.hply - 1], san);
    refresh_legal();
    return 1;
}

KEEP void w_undo(void) {
    if (game.hply > 0) unmake_move(&game);
    refresh_legal();
}

KEEP int w_ply(void) { return game.hply; }
KEEP int w_side(void) { return game.side; }
KEEP int w_piece(int sq) { return game.sq[sq]; }
KEEP int w_in_check(void) { return in_check(&game, game.side); }
KEEP int w_move_at(int ply) { return ply >= 0 && ply < game.hply ? game.hist[ply].move : NO_MOVE; }
KEEP const char *w_san_at(int ply) { return ply >= 0 && ply < game.hply ? sanList[ply] : ""; }

KEEP int w_status(void) {
    if (game.hply >= HISTORY_LIMIT) return STATUS_MOVE_LIMIT;
    return game_status(&game);
}

KEEP const char *w_move_uci(int m) {
    move_to_uci(m, textBuf);
    return textBuf;
}

KEEP int w_parse_uci(const char *s) { return parse_uci_move(&game, s); }

KEEP const char *w_move_san(int m) {
    move_to_san(&game, m, textBuf);
    return textBuf;
}

KEEP const char *w_fen(void) {
    pos_get_fen(&game, textBuf);
    return textBuf;
}

/* SAN of a line of UCI moves played from the current position, e.g. a principal variation */
KEEP const char *w_line_san(const char *uciLine) {
    static Position tmp;
    tmp = game;
    char *o = textBuf;
    *o = 0;
    const char *s = uciLine;
    while (*s) {
        while (*s == ' ') s++;
        char mv[8];
        int k = 0;
        while (s[k] && s[k] != ' ' && k < 6) { mv[k] = s[k]; k++; }
        mv[k] = 0;
        s += k;
        while (*s && *s != ' ') s++;
        if (!k) break;
        Move m = parse_uci_move(&tmp, mv);
        if (m == NO_MOVE || tmp.hply >= MAX_HIST - 1) break;
        char san[16];
        move_to_san(&tmp, m, san);
        if (o - textBuf > (int)sizeof(textBuf) - 40) break;
        if (tmp.side == WHITE) o += sprintf(o, "%s%d. ", o == textBuf ? "" : " ", tmp.fullmove);
        else if (o == textBuf) o += sprintf(o, "%d... ", tmp.fullmove);
        else *o++ = ' ';
        o += sprintf(o, "%s", san);
        make_move(&tmp, m);
    }
    return textBuf;
}

/* ====================================================================== */
/*  Search instance (Web Worker)                                          */
/* ====================================================================== */

/* reports a finished iteration to the worker script (the onIter option of the module) */
EM_JS(void, js_on_iter, (int depth, int seldepth, int score, double nodes, int timeMs, const char *pv), {
    if (Module['onIter'])
        Module['onIter']({ depth: depth, seldepth: seldepth, score: score, nodes: nodes,
                           time: timeMs, pv: UTF8ToString(pv) });
});

static int usedBook;

static void on_iter(void *ctx, const IterInfo *it) {
    (void)ctx;
    char pv[MAX_PLY * 6 + 8], *o = pv;
    *o = 0;
    for (int i = 0; i < it->pvlen && i < 32; i++) {
        char u[8];
        move_to_uci(it->pv[i], u);
        o += sprintf(o, i ? " %s" : "%s", u);
    }
    js_on_iter(it->depth, it->seldepth, it->score, (double)it->nodes, it->time_ms, pv);
}

KEEP void w_init_search(void) {
    engine_init();
    pos_set_fen(&game, START_FEN);
}

KEEP void w_engine_new_game(void) { engine_new_game(); }

/*
 * Searches the game given as UCI moves from the starting position.
 * level < 0 means a hint search of hintMs milliseconds.
 * Returns the move in UCI notation, or "" when there is no legal move.
 */
KEEP const char *w_think(const char *uciMoves, int level, int hintMs, unsigned seed) {
    pos_set_fen(&game, START_FEN);
    const char *s = uciMoves;
    while (*s) {
        while (*s == ' ') s++;
        char mv[8];
        int k = 0;
        while (s[k] && s[k] != ' ' && k < 6) { mv[k] = s[k]; k++; }
        mv[k] = 0;
        s += k;
        while (*s && *s != ' ') s++;
        if (!k) break;
        Move m = parse_uci_move(&game, mv);
        if (m == NO_MOVE || game.hply >= HISTORY_LIMIT) break;
        make_move(&game, m);
    }

    SearchLimits lim;
    Move best = NO_MOVE;
    usedBook = 0;
    if (level >= 0) {
        if (level >= NUM_LEVELS) level = NUM_LEVELS - 1;
        level_search_limits(level, &lim);
        if (LEVELS[level].book && game.hply < BOOK_MAX_PLY) {
            best = book_move(&game, seed);
            usedBook = best != NO_MOVE;
        }
    } else {
        memset(&lim, 0, sizeof(lim));
        lim.time_ms = hintMs;
    }
    lim.on_iter = on_iter;
    if (best == NO_MOVE) best = search_best_move(&game, &lim, NULL);

    if (best == NO_MOVE) textBuf[0] = 0;
    else move_to_uci(best, textBuf);
    return textBuf;
}

KEEP int w_used_book(void) { return usedBook; }

/* shared */
KEEP int w_num_levels(void) { return NUM_LEVELS; }
KEEP const char *w_level_name(int i) { return i >= 0 && i < NUM_LEVELS ? LEVELS[i].name : ""; }
KEEP int w_level_delay(int i) { return i >= 0 && i < NUM_LEVELS ? LEVELS[i].min_delay_ms : 0; }
KEEP int w_default_level(void) { return DEFAULT_LEVEL; }
