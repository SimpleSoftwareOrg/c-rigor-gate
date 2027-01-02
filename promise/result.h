#ifndef PROMISE_RESULT_H
#define PROMISE_RESULT_H

#include "cbmc.h"
#include "compare.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    const char *path;
    const char *arch;
    uint32_t unwind;
} promise_output_t;

typedef struct {
    const char *path;
    const compare_opts_t *opts;
} promise_compare_output_t;

bool promise_write_result(const promise_output_t *output, const promise_entry_t *entries, uint32_t count,
                          promise_verdict_t verdict);

/* Nothing was proved: the place in promise_refusal() stands first. */
bool promise_write_refused(const promise_output_t *output);

bool promise_write_compare_result(const promise_compare_output_t *output, const compare_entry_t *entries,
                                  uint32_t count, compare_verdict_t verdict);

#endif
