/* Runs a single CBMC invocation with time, memory and output limits. */
#ifndef PROMISE_SPAWN_H
#define PROMISE_SPAWN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    bool finished;
    bool signaled;
    bool timed_out;
    bool output_overflow;
    int exit_code;
    int term_signal;
    size_t out_len;
    size_t err_len;
    const char *error;
} spawn_outcome_t;

bool spawn_run(const char *program, char *const argv[], char *const envp[], char *out_buf, size_t out_cap, char *err_buf,
               size_t err_cap, bool account_cost, spawn_outcome_t *outcome);

#endif
