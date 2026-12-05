/*
 * Engine worker thread.
 */
#include "worker.h"
#include "levels.h"

#include <string.h>

#define HINT_TIME_MS      1500
#define WORKER_STACK_SIZE (64u * 1024u * 1024u)   /* the search recurses deeply */

typedef struct {
    Position pos;
    SearchLimits lim;
    int id, mode, useBook, minDelay;
    unsigned seed;
    int usedBook;        /* result */
} Job;

static HWND notifyWindow;
static Job job;
static HANDLE thread = NULL;
static volatile int stopFlag = 0;
static int busy = 0, jobCounter = 0;
static CRITICAL_SECTION infoLock;
static IterInfo latestInfo;

static void on_iteration(void *ctx, const IterInfo *it) {
    (void)ctx;
    EnterCriticalSection(&infoLock);
    latestInfo = *it;
    LeaveCriticalSection(&infoLock);
    PostMessageW(notifyWindow, WM_ENGINE_INFO, (WPARAM)job.id, 0);
}

static DWORD WINAPI worker_main(LPVOID arg) {
    (void)arg;
    int64_t t0 = now_ms();
    Move m = NO_MOVE;
    job.usedBook = 0;
    if (job.useBook) {
        m = book_move(&job.pos, job.seed);
        job.usedBook = m != NO_MOVE;
    }
    if (m == NO_MOVE) m = search_best_move(&job.pos, &job.lim, NULL);
    /* weak levels answer instantly, which feels unnatural: wait a little */
    while (!stopFlag && now_ms() - t0 < job.minDelay) Sleep(10);
    PostMessageW(notifyWindow, WM_ENGINE_DONE, (WPARAM)m, (LPARAM)job.id);
    return 0;
}

void worker_init(HWND notify) {
    notifyWindow = notify;
    InitializeCriticalSection(&infoLock);
}

static void join_thread(void) {
    if (!thread) return;
    WaitForSingleObject(thread, INFINITE);
    CloseHandle(thread);
    thread = NULL;
}

void worker_cancel(void) {
    if (thread) {
        stopFlag = 1;
        join_thread();
    }
    busy = 0;
}

void worker_start(const Position *pos, JobRequest req) {
    worker_cancel();
    job.pos = *pos;
    if (req.mode == JOB_PLAY) {
        const Level *lv = &LEVELS[req.level];
        level_search_limits(req.level, &job.lim);
        job.useBook = lv->book && pos->hply < BOOK_MAX_PLY;
        job.minDelay = lv->min_delay_ms;
    } else {
        memset(&job.lim, 0, sizeof(job.lim));
        job.lim.time_ms = HINT_TIME_MS;
        job.useBook = 0;
        job.minDelay = 0;
    }
    job.lim.stop = &stopFlag;
    job.lim.on_iter = on_iteration;
    job.mode = req.mode;
    job.id = ++jobCounter;
    job.seed = (unsigned)GetTickCount() ^ ((unsigned)pos->hply * 2654435761u);
    stopFlag = 0;
    busy = 1;
    thread = CreateThread(NULL, WORKER_STACK_SIZE, worker_main, NULL, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    if (!thread) busy = 0;
}

int worker_busy(void) { return busy; }
int worker_mode(void) { return job.mode; }
int worker_is_current(int jobId) { return busy && jobId == job.id; }
int worker_used_book(void) { return job.usedBook; }

void worker_finish(void) {
    join_thread();
    busy = 0;
}

void worker_latest_info(IterInfo *out) {
    EnterCriticalSection(&infoLock);
    *out = latestInfo;
    LeaveCriticalSection(&infoLock);
}
