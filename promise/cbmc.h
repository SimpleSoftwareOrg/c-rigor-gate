/* Discovery of promises in preprocessed C and evaluation via CBMC `--json-ui`. */
#ifndef PROMISE_CBMC_H
#define PROMISE_CBMC_H

#include "json.h"
#include "limits.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    PROMISE_PROVED = 0,
    PROMISE_VIOLATED,
    PROMISE_BOUNDED,
    PROMISE_VACUOUS
} promise_verdict_t;

typedef struct {
    char name[PROMISE_NAME_MAX];
    char json_value[PROMISE_VALUE_MAX];
} promise_field_t;

typedef struct {
    char name[PROMISE_NAME_MAX];
    char property[PROMISE_PROP_MAX];
    promise_verdict_t verdict;
    promise_field_t given[PROMISE_MAX_FIELDS];
    uint32_t given_count;
    promise_field_t got[PROMISE_MAX_FIELDS];
    uint32_t got_count;
} promise_entry_t;

typedef struct {
    char dir[PROMISE_PATH_MAX];
    char link_path[PROMISE_PATH_MAX + 8];
    char path_env[PROMISE_PATH_MAX + 8];
    char tmp_env[PROMISE_PATH_MAX + 16];
    char sysroot_env[2 * PROMISE_PATH_MAX + 48];
    char *envp[5];
    bool active;
} promise_cpp_env_t;

typedef struct {
    const char *cbmc_path;
    const char *cpp_path;
    const char *sysroot;
    char *const *cbmc_env;
    const char *input_path;
    const char *test_input_path;
    const char *arch;
    uint32_t unwind;
} promise_opts_t;

/* Why the last run of the prover gave nothing. Only a limit of the run itself (time, memory, output) is an answer about a program;
 * everything else is a fault of the check. */
typedef enum {
    PROMISE_CAUSE_NONE = 0,
    PROMISE_CAUSE_TIME,
    PROMISE_CAUSE_MEMORY,
    PROMISE_CAUSE_OUTPUT,
    PROMISE_CAUSE_FAULT
} promise_call_cause_t;

typedef enum {
    PROMISE_CALL_OK = 0,
    PROMISE_CALL_NOT_FINISHED,
    PROMISE_CALL_ERROR
} promise_call_status_t;

bool promise_discover(const char *source, size_t len, char names[][PROMISE_NAME_MAX], uint32_t *out_count,
                      const char **error);

bool promise_discover_ex(const char *source, size_t len, bool allow_empty, char names[][PROMISE_NAME_MAX],
                         uint32_t *out_count, const char **error);

/* Refuses assumptions and words that would make the proof of one promise hollow. Comes before promise_check_one. */
bool promise_guard_one(const promise_opts_t *opts, const char *name, const char **error, char *err_out, size_t err_cap);

bool promise_check_one(const promise_opts_t *opts, const char *name, promise_entry_t *entry, const char **error,
                       char *err_out, size_t err_cap);

const char *promise_verdict_name(promise_verdict_t verdict);

char *promise_stdout_buf(void);
size_t promise_stdout_cap(void);
void promise_stdout_limit_set(size_t limit);

bool promise_cpp_setup(const char *cpp_path, const char *sysroot, promise_cpp_env_t *env, const char **error);
void promise_cpp_cleanup(promise_cpp_env_t *env);
bool promise_cpp_probe(const promise_cpp_env_t *env, const char **error);

/* Of the last promise_cbmc_run_args since the reset. */
promise_call_cause_t promise_cbmc_cause(void);

void promise_cbmc_cause_reset(void);

/* The prover ran into its limit of time, memory or output. */
bool promise_cbmc_at_limit(void);

bool promise_cbmc_check_messages(const json_doc_t *doc, const char **error);

promise_call_status_t promise_cbmc_run_args(const char *cbmc_path, char *const argv[], char *const envp[],
                                            int *out_exit, size_t *out_len, bool allow_any_exit, const char **error,
                                            char *err_out, size_t err_cap);

promise_call_status_t promise_cbmc_check_fn(const promise_opts_t *opts, const char *function_name, bool with_trace,
                                            int *out_exit, size_t *out_len, const char **error, char *err_out,
                                            size_t err_cap);

bool promise_parse_cbmc_doc(const char *text, size_t len, int exit_code, json_doc_t *doc, uint32_t *out_result_id,
                            const char **error);

bool promise_scan_results(const json_doc_t *doc, uint32_t result_id, bool allow_unknown, uint32_t *first_violation,
                          uint32_t *first_unwind, const char **error);

bool promise_is_unwind_failure(const json_doc_t *doc, uint32_t item_id);

void promise_copy_property(const json_doc_t *doc, uint32_t item_id, char *out, size_t cap);

void promise_extract_trace_values(const json_doc_t *doc, uint32_t prop_id, promise_entry_t *entry);

#endif
