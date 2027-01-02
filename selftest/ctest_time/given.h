/* One processor and its clock, in given numbers, for the time limits of ctest (selftest/ctest.sh, docs/ctest.md "Time limits"). given.c
 * defines clock_gettime, wait4 and read, and the linker takes a definition of the program before that of libc. So the ctest that every test
 * links gets its clock, the times in /proc and the processor time of an ended process from here; the processes, their parents, groups and
 * sessions are real. The busy processes and `outside` busy processes of the host share the processor evenly, and each waits for the rest
 * of the time. None of them uses the real processor: they block. The clock goes given_step_ms forward each time ctest reads it, but only
 * while the test has set the scene, and it stands still from the moment the test has reached the end of its work. */
#ifndef GIVEN_H
#define GIVEN_H

#include <stdint.h>

/* How far one read of the clock moves it; each scenario defines it. */
extern const int64_t given_step_ms;

/* What a test calls: first given_scene, then its processes call given_busy or given_ended, then it calls given_run. */
void given_scene(int outside);
void given_busy(void);                      /* this process wants the processor from here on */
_Noreturn void given_ended(int64_t cpu_ms); /* this process used cpu_ms of it and ends */
void given_run(int busy, int ended);        /* when so many processes are busy and so many are reaped, the clock runs */
_Noreturn void given_stay(void);            /* blocks for ever */
void given_work(int outside, int64_t ms);   /* the test needs ms of the processor and returns */
void given_nap(int64_t ms, int ended);      /* given_run for ended processes; the test sleeps until ms after its scene and returns */

#endif
