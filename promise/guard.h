/* Soundness guards for the bounded promise prover (`gate//promise:run`). */
#ifndef PROMISE_GUARD_H
#define PROMISE_GUARD_H

#include "cbmc.h"
#include "rename.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PROMISE_HARNESS_FILE "__gate_promise_harness.c"

void promise_guard_set_source(const char *src, size_t len);

void promise_guard_set_compare_sources(const char *old_src, size_t old_len, const char *new_src, size_t new_len,
                                       const promise_sys_state_t *sys);

bool promise_check_no_reserved_names(const char *src, size_t len, const char **error);

bool promise_check_pragmas(const char *src, size_t len, const char **error);

bool promise_check_no_asm_tokens(const char *src, size_t len, const promise_sys_state_t *sys, const char **error);

bool promise_check_reserved_allowlist(const char *src, size_t len, const promise_sys_state_t *sys, const char **error);

bool promise_check_attributes(const char *src, size_t len, const promise_sys_state_t *sys, const char **error);

bool promise_check_type_words(const char *src, size_t len, const promise_sys_state_t *sys, const char **error);

bool promise_verify_prove_test_equiv(const char *prove_src, size_t prove_len, const char *test_src, size_t test_len,
                                     const char **error);

bool promise_guard_check_tokens(const char **error);

bool promise_check_goto_assumes(const promise_opts_t *opts, const char *entry_fn, uint32_t expected_assumes,
                                const char **error, char *err_out, size_t err_cap);

bool promise_write_temp_file(const char *data, size_t len, char out_path[PROMISE_PATH_MAX], const char **error);

#endif
