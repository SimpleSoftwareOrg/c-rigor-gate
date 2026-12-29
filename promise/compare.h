/* Compares two preprocessed promise files (OLD.i, NEW.i) within the OLD unwind bound. */
#ifndef PROMISE_COMPARE_H
#define PROMISE_COMPARE_H

#include "cbmc.h"
#include "limits.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    CMP_KEPT = 0,
    CMP_NEW,
    CMP_UNDECIDED,
    CMP_REMOVED,
    CMP_WEAKENED
} compare_verdict_t;

typedef enum {
    CMP_STRONGER_NONE = 0,
    CMP_STRONGER_TRUE,
    CMP_STRONGER_FALSE,
    CMP_STRONGER_NULL
} compare_stronger_t;

typedef struct {
    char name[PROMISE_NAME_MAX];
    char failed[8];
    char reason[PROMISE_REASON_MAX];
    char property[PROMISE_PROP_MAX];
    compare_verdict_t verdict;
    compare_stronger_t stronger;
    promise_field_t given[PROMISE_MAX_FIELDS];
    uint32_t given_count;
    promise_field_t got[PROMISE_MAX_FIELDS];
    uint32_t got_count;
} compare_entry_t;

typedef struct {
    const char *cbmc_path;
    const char *cpp_path;
    char *const *cbmc_env;
    const char *old_path;
    const char *new_path;
    const char *test_input_path;
    const char *arch;
    const char *only_function;
    uint32_t old_unwind;
    uint32_t new_unwind;
    bool check_pair;
} compare_opts_t;

const char *compare_verdict_name(compare_verdict_t verdict);

compare_verdict_t compare_overall_verdict(const compare_entry_t *entries, uint32_t count);

bool compare_run(const compare_opts_t *opts, const char *old_src, size_t old_len, const char *new_src, size_t new_len,
                 compare_entry_t *entries, uint32_t *out_count, const char **error, char *err_out, size_t err_cap);

#endif
