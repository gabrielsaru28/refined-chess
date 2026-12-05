/*
 * UCI protocol, so the engine can be used from Arena, Cute Chess, etc.
 * The search runs on a worker thread so "stop" is handled while thinking.
 */
#include "cli.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <process.h>
#endif

#define UCI_CONTEMPT    10
#define DEFAULT_MOVES_TO_GO 30

static Position uciPos;
static SearchLimits uciLimits;
static volatile int uciStop = 0;
#ifdef _WIN32
static HANDLE searchThread = NULL;
#endif

void print_uci_info(void *ctx, const IterInfo *it) {
    (void)ctx;
    printf("info depth %d seldepth %d score ", it->depth, it->seldepth);
    if (it->score >= MATE_BOUND) printf("mate %d", (MATE_SCORE - it->score + 1) / 2);
    else if (it->score <= -MATE_BOUND) printf("mate -%d", (MATE_SCORE + it->score) / 2);
    else printf("cp %d", it->score);
    printf(" nodes %llu time %d nps %llu pv", (unsigned long long)it->nodes, it->time_ms,
           (unsigned long long)(it->time_ms ? it->nodes * 1000 / it->time_ms : 0));
    for (int i = 0; i < it->pvlen; i++) {
        char buf[8];
        move_to_uci(it->pv[i], buf);
        printf(" %s", buf);
    }
    printf("\n");
    fflush(stdout);
}

/* ---------------------------------------------------------------------- */
/*  Search thread                                                         */
/* ---------------------------------------------------------------------- */

static void search_and_report(void) {
    IterInfo res;
    Move m = search_best_move(&uciPos, &uciLimits, &res);
    char buf[8];
    move_to_uci(m, buf);
    printf("bestmove %s\n", buf);
    fflush(stdout);
}

#ifdef _WIN32
static unsigned __stdcall search_thread_main(void *arg) { (void)arg; search_and_report(); return 0; }
#endif

static void start_search(void) {
#ifdef _WIN32
    searchThread = (HANDLE)_beginthreadex(NULL, 0, search_thread_main, NULL, 0, NULL);
#else
    search_and_report();
#endif
}

static void wait_for_search(void) {
#ifdef _WIN32
    if (searchThread) {
        WaitForSingleObject(searchThread, INFINITE);
        CloseHandle(searchThread);
        searchThread = NULL;
    }
#endif
}

/* ---------------------------------------------------------------------- */
/*  Commands                                                              */
/* ---------------------------------------------------------------------- */

/* position [startpos | fen <fen>] [moves <m1> <m2> ...] */
static void cmd_position(char *line) {
    char *moves = strstr(line, " moves");
    if (moves) *moves = 0;
    if (strstr(line, "startpos")) {
        pos_set_fen(&uciPos, START_FEN);
    } else {
        char *f = strstr(line, "fen ");
        if (f) pos_set_fen(&uciPos, f + 4);
    }
    if (!moves) return;
    for (char *tok = strtok(moves + 6, " \t\r\n"); tok; tok = strtok(NULL, " \t\r\n")) {
        Move m = parse_uci_move(&uciPos, tok);
        if (m == NO_MOVE) break;
        make_move(&uciPos, m);
        /* keep the history buffer from overflowing on very long games */
        if (uciPos.hply > MAX_HIST - MAX_PLY - 8) {
            char fen[128];
            pos_get_fen(&uciPos, fen);
            pos_set_fen(&uciPos, fen);
        }
    }
}

static int int_after(const char *line, const char *key, int def) {
    const char *s = strstr(line, key);
    return s ? atoi(s + strlen(key)) : def;
}

/* simple time management: an equal share of the remaining time plus most of the increment */
static int allocate_time(int remaining, int increment, int movesToGo) {
    int mtg = movesToGo > 0 ? movesToGo : DEFAULT_MOVES_TO_GO;
    int alloc = remaining / mtg + increment * 3 / 4;
    if (alloc > remaining - 50) alloc = remaining - 50;
    if (alloc < 10) alloc = 10;
    return alloc;
}

/* go [wtime N btime N winc N binc N movestogo N | movetime N | depth N | infinite] */
static void cmd_go(const char *line) {
    memset(&uciLimits, 0, sizeof(uciLimits));
    uciStop = 0;
    uciLimits.stop = &uciStop;
    uciLimits.on_iter = print_uci_info;
    uciLimits.contempt = UCI_CONTEMPT;
    uciLimits.max_depth = int_after(line, "depth ", 0);

    int movetime = int_after(line, "movetime ", -1);
    if (movetime > 0) {
        uciLimits.time_ms = movetime;
    } else if (!strstr(line, "infinite")) {
        int white = uciPos.side == WHITE;
        int remaining = int_after(line, white ? "wtime " : "btime ", -1);
        int increment = int_after(line, white ? "winc " : "binc ", 0);
        if (remaining >= 0) uciLimits.time_ms = allocate_time(remaining, increment, int_after(line, "movestogo ", 0));
    }
    start_search();
}

static void strip_bom(char *line) {
    if ((unsigned char)line[0] == 0xEF && (unsigned char)line[1] == 0xBB && (unsigned char)line[2] == 0xBF)
        memmove(line, line + 3, strlen(line + 3) + 1);
}

int run_uci(void) {
    static char line[16384];
    pos_set_fen(&uciPos, START_FEN);
    setvbuf(stdout, NULL, _IONBF, 0);

    while (fgets(line, sizeof(line), stdin)) {
        line[strcspn(line, "\r\n")] = 0;
        strip_bom(line);
        if (!strcmp(line, "uci")) {
            printf("id name Refined Chess 1.0\nid author Refined Chess\nuciok\n");
        } else if (!strcmp(line, "isready")) {
            printf("readyok\n");
        } else if (!strcmp(line, "ucinewgame")) {
            wait_for_search();
            engine_new_game();
        } else if (!strncmp(line, "position", 8)) {
            wait_for_search();
            cmd_position(line);
        } else if (!strncmp(line, "go", 2)) {
            wait_for_search();
            cmd_go(line);
        } else if (!strcmp(line, "stop")) {
            uciStop = 1;
            wait_for_search();
        } else if (!strcmp(line, "quit")) {
            break;
        } else if (!strcmp(line, "d")) {   /* debug: show the current position */
            char fen[128];
            pos_get_fen(&uciPos, fen);
            printf("%s\neval %d\n", fen, evaluate(&uciPos));
        }
    }
    uciStop = 1;
    wait_for_search();
    return 0;
}
