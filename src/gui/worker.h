/*
 * Runs the engine on a background thread so the window stays responsive.
 * Progress and results are posted to the window as messages.
 */
#ifndef REFINED_WORKER_H
#define REFINED_WORKER_H

#define WIN32_LEAN_AND_MEAN
#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>

#include "engine.h"

/* WPARAM = best move, LPARAM = job id */
#define WM_ENGINE_DONE (WM_APP + 1)
/* WPARAM = job id; fetch the data with worker_latest_info() */
#define WM_ENGINE_INFO (WM_APP + 2)

enum { JOB_PLAY, JOB_HINT };

typedef struct {
    int mode;            /* JOB_PLAY or JOB_HINT */
    int level;           /* JOB_PLAY: index into LEVELS */
} JobRequest;

void worker_init(HWND notify);
void worker_start(const Position *pos, JobRequest req);   /* cancels a running job first */
void worker_cancel(void);
int  worker_busy(void);
int  worker_mode(void);
int  worker_is_current(int jobId);       /* is this message from the job still running? */
void worker_finish(void);                /* call on WM_ENGINE_DONE: joins the thread */
int  worker_used_book(void);             /* did the finished job play a book move? */
void worker_latest_info(IterInfo *out);

#endif
