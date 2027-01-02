#ifndef PROMISE_CALLERS_H
#define PROMISE_CALLERS_H

#include "cbmc.h"
#include "json.h"
#include "limits.h"
#include "sources.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#define CALLERS_MAX_PROMISE_FILES 64U
#define CALLERS_MAX_PROMISES 128U
#define CALLERS_MAX_SOURCES 64U
#define CALLERS_MAX_CALLS 256U
#define CALLERS_MAX_PARAMS 32U
#define CALLERS_MAX_DEFS 2048U
#define CALLERS_BODY_TOKENS 1048576U
#define CALLERS_HEADER_TOKENS 512U
#define CALLERS_AGGREGATE_TOKENS 256U
#define CALLERS_DECL_TEXT 256U
#define CALLERS_HARNESS_LIMIT 1048576U
/* Names of the runner in the prover's program; no given text may hold one. */
#define CALLERS_OWN_NAMES "ctest_callers_"
#define CALLERS_TEMP_MAX 256U
#define CALLERS_MAX_HAVOC_OBJECTS 512U
#define CALLERS_MAX_OUTSIDE 2048U
#define CALLERS_MAX_REASONS 64U
#define CALLERS_MAX_MODULE_ENTRIES (CALLERS_MAX_DEFS + CALLERS_MAX_OUTSIDE)

typedef enum {
    CALLERS_WORD_SHOWN = 0,
    CALLERS_WORD_NOT_SHOWN,
    CALLERS_WORD_UNDECIDED
} callers_word_t;

typedef enum {
    CALLERS_BIND_MEMBER = 0,
    CALLERS_BIND_CAST
} callers_bind_kind_t;

typedef struct {
    char type_decl[CALLERS_DECL_TEXT];
    char type_cast[CALLERS_DECL_TEXT];
    char var_name[64];
    bool bad;
} callers_param_t;

typedef struct {
    bool valid;
    bool returns_void;
    bool bad_params;
    bool return_known;
    char return_type[CALLERS_DECL_TEXT];
    uint32_t param_count;
    callers_param_t params[CALLERS_MAX_PARAMS];
} callers_proto_t;

typedef struct {
    callers_bind_kind_t kind;
    char member[PROMISE_NAME_MAX];
    char cast_type[CALLERS_DECL_TEXT];
} callers_bind_arg_t;

typedef struct {
    bool valid;
    uint32_t arg_count;
    callers_bind_arg_t args[CALLERS_MAX_PARAMS];
} callers_binding_t;

typedef struct {
    char name[PROMISE_NAME_MAX];
    uint32_t file_index;
    callers_proto_t proto;
    callers_binding_t binding;
    bool reads_state; /* `requires` reads data that can change, and so there is no binding */
    char original_name[PROMISE_NAME_MAX + 32U];
} callers_promise_t;

typedef struct {
    char name[PROMISE_NAME_MAX];
    char file[PROMISE_PATH_MAX];
    uint32_t line;
    bool is_static;
    size_t offset;
    size_t token_length;
    uint32_t source_index;
    bool uses_text;
    bool uses_program;
    bool construct;
    bool calls_pointer; /* itself, or by an inline function of a tool header */
    size_t header_start;
    size_t body_start;
    size_t body_end;
    char trigger_callee[PROMISE_NAME_MAX];
    char trigger_file[PROMISE_PATH_MAX];
    uint32_t trigger_line;
} callers_def_t;

typedef struct {
    char callee[PROMISE_NAME_MAX];
    char file[PROMISE_PATH_MAX];
    uint32_t line;
    bool attached;
    bool in_program;
    char caller[PROMISE_NAME_MAX];
    char program[PROMISE_NAME_MAX];
    uint32_t program_calls;
    uint32_t instance_calls;
} callers_outside_t;

typedef struct {
    char caller[PROMISE_NAME_MAX];
    bool has_caller;
    char file[PROMISE_PATH_MAX];
    uint32_t line;
    long spool_offset;
    size_t spool_length;
} callers_module_entry_t;

typedef struct {
    char reason[64];
    uint32_t count;
} callers_reason_count_t;

typedef struct {
    uint32_t callers;
    uint32_t calls;
    uint32_t shown;
    uint32_t not_shown;
    uint32_t undecided;
    callers_reason_count_t reasons[CALLERS_MAX_REASONS];
    uint32_t reason_count;
} callers_totals_t;

typedef struct {
    char callee[PROMISE_NAME_MAX];
    char file[PROMISE_PATH_MAX];
    uint32_t line;
    bool indirect;
    bool construct;
    bool in_program; /* a call of the prover's program stands for it */
    bool coverage_seen;
    bool coverage_failed;
    uint32_t coverage_hits;
    callers_word_t word;
    bool under_own; /* shown only because the promise of the caller itself was assumed */
    char reason[64];
    promise_field_t given[PROMISE_MAX_FIELDS];
    uint32_t given_count;
} callers_call_t;

typedef struct {
    const char *input_path;
    const char *shown_path;
    char temp_path[PROMISE_PATH_MAX];
    bool is_caller_source;
} callers_source_info_t;

typedef struct {
    const char *input_path;
    char temp_path[PROMISE_PATH_MAX];
    uint32_t promise_start;
    uint32_t promise_count;
} callers_promise_file_t;

/* `program_name`: the body of a promised function has another name in the prover's program, where its own name is the check of a call. */
typedef struct {
    char name[PROMISE_NAME_MAX];
    char program_name[PROMISE_NAME_MAX + 32U];
    char file[PROMISE_PATH_MAX];
    bool found;
    uint32_t source_index;
    callers_proto_t proto;
    bool has_own;
    const callers_promise_t *promise;
    bool caller_input_bad;
    uint32_t call_count;
    callers_call_t calls[CALLERS_MAX_CALLS];
} callers_caller_t;

typedef struct {
    size_t off;
    size_t len;
    uint32_t line;
    uint32_t file_id;
    uint8_t kind;
} callers_tok_t;

typedef struct {
    bool enabled;
    bool every_caller;
    uint32_t caller_def_source;
    size_t caller_def_offset;
    const char *caller_name;
    const char *promise_files[CALLERS_MAX_PROMISE_FILES];
    bool is_promised_here[CALLERS_MAX_PROMISE_FILES]; /* the sources of this module define its functions */
    uint32_t promise_file_count;
} callers_options_t;

typedef struct {
    uint32_t file_id;
    char name[PROMISE_SYMBOL_NAME_MAX + 1U];
} callers_havoc_object_t;

typedef struct {
    callers_promise_file_t promise_files[CALLERS_MAX_PROMISE_FILES];
    uint32_t promise_file_count;
    callers_promise_t promises[CALLERS_MAX_PROMISES];
    uint32_t promise_count;
    callers_source_info_t sources[CALLERS_MAX_SOURCES];
    uint32_t source_count;
    callers_def_t defs[CALLERS_MAX_DEFS];
    uint32_t def_count;
    callers_caller_t caller;
    const callers_options_t *options;
    const promise_opts_t *proof_opts;
    char text[PROMISE_COMBINED_LIMIT_BYTES];
    size_t text_length;
    char harness[CALLERS_HARNESS_LIMIT];
    size_t harness_length;
    bool harness_overflow;
    callers_tok_t body[CALLERS_BODY_TOKENS];
    uint32_t body_count;
    bool state_hazard;
    bool binding_hazard;
    bool has_fault;
    char fault_file[PROMISE_PATH_MAX];
    uint32_t fault_line;
    uint32_t havoc_object_count;
    callers_havoc_object_t havoc_objects[CALLERS_MAX_HAVOC_OBJECTS];
    callers_outside_t outside[CALLERS_MAX_OUTSIDE];
    uint32_t outside_count;
    callers_module_entry_t module_entries[CALLERS_MAX_MODULE_ENTRIES];
    uint32_t module_entry_count;
    callers_totals_t totals;
} callers_context_t;

typedef struct {
    size_t offset;
    size_t length;
    char replacement[2048];
} callers_rename_t;

callers_context_t *callers_context(void);

bool callers_text_read(const char *path, size_t *out_length, const char **error);

bool callers_temp_write(const char *body, size_t body_length, const callers_rename_t *renames, uint32_t rename_count,
                        const char *appendix, size_t appendix_length, char path_out[PROMISE_PATH_MAX],
                        const char **error);

bool callers_temp_open(char path_out[PROMISE_PATH_MAX], const char *suffix, const char **error);

void callers_temp_cleanup(void);

/* Refuses a text that names the harness or one of the runner's own names. */
bool callers_text_is_free(const char *text, const char **error);

bool callers_harness_reset(void);

bool callers_harness_append(const char *text, size_t length);

bool callers_harness_printf(const char *format, ...);

bool callers_parse_param_list(const char *text, const callers_tok_t *tokens, uint32_t start, uint32_t end,
                              callers_proto_t *proto);

bool callers_lex_prototype(const char *text, size_t length, const char *shown_path, const char *function_name,
                           callers_proto_t *proto, bool *found, const char **error);

bool callers_lex_function(const char *text, size_t length, const char *shown_path, const char *function_name,
                          callers_proto_t *proto, bool *found, uint32_t *body_start, uint32_t *body_count,
                          const char **error);

/* The words before the body that callers_lex_function found last. */
const callers_tok_t *callers_lex_found_header(uint32_t *count);

bool callers_lex_scan_defs(const char *text, size_t length, const char *shown_path, uint32_t source_index,
                           const char **error);

bool callers_lex_mentions_only_prototypes(const char *text, size_t length, const char *shown_path, bool *has_any,
                                          bool *only_prototypes, const char **error);

bool callers_lex_annotate_source(const char *text, size_t length, const char *shown_path, uint32_t source_index,
                                 const char **error);

bool callers_add_outside_use(const callers_outside_t *found, const char **error);

bool callers_add_construct_call(const char *callee, const char *file, uint32_t line, const char **error);

bool callers_escape_prepare(const promise_opts_t *opts, const char **error);

bool callers_escape_instruction(const json_doc_t *doc, uint32_t instruction, bool *hazard, const char **error);

bool callers_lex_binding(const char *text, size_t length, const char *shown_path, const char *function_name,
                         const callers_proto_t *proto, callers_binding_t *binding, const char **error);

bool callers_binding_check_members(const char *text, size_t length, const char *shown_path, const char *promise_name,
                                   const callers_binding_t *binding, const char **error);

bool callers_discover_promises(const char *text, size_t length, char names[][PROMISE_NAME_MAX], uint32_t *count,
                               const char **error);

bool callers_prepare_promises(const char **error);

/* The index of a promise, or -1. */
int callers_promise_named(const char *name);

/* `is_free`: without assuming it. */
void callers_apply_own_promise(const callers_def_t *def, bool is_free);

/* A call of a promise without a binding may leave anything behind, so nothing else of its caller is shown. */
void callers_note_unbound(const callers_promise_t *promise);

bool callers_build_promise_files(const char **error);

bool callers_make_caller_entry(const char **error);

bool callers_make_own_entry(const callers_promise_t *promise, const char **error);

bool callers_make_stub(const callers_promise_t *promise, const char **error);

bool callers_harness_begin(const char **error);

bool callers_havoc_prototypes(const char **error);

bool callers_havoc_function(uint32_t file_id, const char **error);

bool callers_havoc_calls(const char **error);

bool callers_sources_setup(const char **error);

bool callers_collect_source_defs(const char **error);

bool callers_annotate_sources(const char **error);

bool callers_scan_caller_sources(const char **error);

int callers_inputs_append(char **argv, int argc);

promise_call_status_t callers_cbmc_call(const promise_opts_t *opts, char *const argv[], bool allow_any_exit,
                                      int *out_exit, size_t *out_len, const char **error);

/* Constructs that the prover and the compiler may read differently, and the functions that they concern (callers_construct.c). */
bool callers_constructs_find(const char **error);

/* The checks that need the syntax trees. The sources that the prover reads are changed copies afterwards. */
bool callers_constructs_read_trees(const promise_opts_t *opts, const char **error);

/* Marks the functions, once they are known. */
bool callers_constructs_assign(const char **error);

/* Every function is concerned. */
bool callers_constructs_everywhere(void);

/* Takes the binding from a promise whose `requires` or `run` does not allow one (callers_requires.c). */
void callers_requires_judge(void);

/* The uses of promised functions in the syntax trees, and which of them the result has a line for (callers_mentions.c). */
bool callers_mentions_collect(const char **error);

void callers_mentions_cover(const callers_call_t *call);

bool callers_mentions_check(const char **error);

/* Whether the word at `offset` is `.` or `->`, so that a name behind it is a member. `...` is another sign, and `-->` is `--` and `>`. */
bool callers_member_sign(const char *text, size_t offset);

bool callers_symbols_precheck(const char **error);

bool callers_symbols_postcheck(const char **error);

bool callers_goto_audit(bool *has_construct, bool *has_no_body, char *no_body_name, size_t no_body_cap,
                        const char **error);

bool callers_goto_discover(const char **error);

int callers_common_proof_args(char **argv, const promise_opts_t *opts);

bool callers_cover_reachability(const promise_opts_t *opts, const char **error);

bool callers_proof_run(bool *has_bound, const char **error);

void callers_finish_calls(bool has_construct, bool has_no_body);

bool callers_write_caller_entry(FILE *out, bool has_caller, const char *caller_name, const char *file, uint32_t line);

bool callers_write_module_result(const promise_opts_t *opts, const char *out_path, FILE *spool,
                                 callers_word_t *overall);

int promise_module_callers_run(const promise_opts_t *opts, const callers_options_t *call_options, const char *out_path);

#endif
