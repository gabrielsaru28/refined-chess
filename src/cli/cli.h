/*
 * Refined Chess command-line tool: the individual commands.
 */
#ifndef REFINED_CLI_H
#define REFINED_CLI_H

#include "engine.h"

int run_perft_suite(void);                                    /* tests.c */
int run_bench(int time_ms);                                   /* bench.c */
int run_selfplay(int games, int levelA, int levelB, int time_override_ms);
int run_uci(void);                                            /* uci.c */

/* prints one UCI "info" line for a finished iteration (ctx unused) */
void print_uci_info(void *ctx, const IterInfo *it);

#endif
