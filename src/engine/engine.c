/*
 * Engine setup and platform glue.
 */
#include "engine.h"
#include "bitboard.h"
#include "eval.h"
#include "position.h"
#include "search.h"
#include "tt.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
int64_t now_ms(void) { return (int64_t)GetTickCount64(); }
#else
#include <time.h>
int64_t now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}
#endif

void engine_init(void) {
    static int initialized = 0;
    if (initialized) return;
    initialized = 1;

    bitboard_init();
    zobrist_init();
    eval_init();
    search_init();
    engine_new_game();
}

void engine_new_game(void) {
    tt_clear();
    search_clear_heuristics();
}
