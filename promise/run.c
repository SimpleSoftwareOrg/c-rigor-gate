/* The gate's bounded prover runner for `c_promise` with `prove = True` (docs/promise.md).
 *
 *   run --cbmc PATH --cpp PATH --sysroot DIR --input FILE.i --test-input TEST.i --unwind N --out FILE [--arch ARCH] [--source FILE.i [--source-path PATH]]...
 *   run --compare OLD.i NEW.i --cbmc PATH --cpp PATH --sysroot DIR --old-unwind N --new-unwind M --out FILE [--arch ARCH] [--function NAME]
 *
 * Proof mode checks that FILE.i and TEST.i match outside PROMISE and CTEST_SUITE, refuses reserved runner names,
 * writes the harness functions itself, checks the goto program for unauthorized ASSUME instructions, runs CBMC on
 * each promise with every check enabled, and writes one line of canonical JSON (schema promise-proof/2).
 * Compare mode asks whether NEW weakens OLD within the OLD unwind bound (schema promise-compare/1).
 * Exit 0: every promise is `proved` (or `kept`/`new`). 1: another verdict. 2: no verdict, and no file. */
#include "agree_tokens.h"
#include "agree_tree.h"
#include "callers.h"
#include "cbmc.h"
#include "compare.h"
#include "cost.h"
#include "every_word.h"
#include "guard.h"
#include "limits.h"
#include "open_values.h"
#include "refusal.h"
#include "rename.h"
#include "result.h"
#include "source_check.h"
#include "sources.h"
#include "symbol_audit.h"
#include "system_regions.h"
#include "system_text.h"
#include "text_marks.h"
#include "text_patch.h"
#include "two_texts.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static char g_input_buf[PROMISE_INPUT_LIMIT_BYTES];
static char g_new_input_buf[PROMISE_INPUT_LIMIT_BYTES];
static char g_harness_buf[PROMISE_COMBINED_LIMIT_BYTES];
static char g_names[PROMISE_MAX_PROMISES][PROMISE_NAME_MAX];
static promise_entry_t g_entries[PROMISE_MAX_PROMISES];
static compare_entry_t g_cmp_entries[PROMISE_MAX_PROMISES];

static bool parse_positive_u32(const char *text, uint32_t *out) {
    if (text == NULL || text[0] == '\0') {
        return false;
    }
    uint64_t value = 0U;
    for (size_t i = 0; text[i] != '\0'; i++) {
        if (text[i] < '0' || text[i] > '9') {
            return false;
        }
        value = value * 10U + (uint64_t)(text[i] - '0');
        if (value > UINT32_MAX) {
            return false;
        }
    }
    if (value == 0U) {
        return false;
    }
    *out = (uint32_t)value;
    return true;
}

static bool parse_source_args(int argc, char **argv, int *index, const char **error) {
    if (strcmp(argv[*index], "--source") == 0 && *index + 1 < argc) {
        const char *path = argv[++(*index)];
        return promise_source_register(promise_sources_active(), path, error);
    }
    if (strcmp(argv[*index], "--source-path") == 0 && *index + 1 < argc) {
        const char *path = argv[++(*index)];
        return promise_source_name(promise_sources_active(), path, error);
    }
    return false;
}

static bool parse_args(int argc, char **argv, bool *is_compare, promise_opts_t *opts, compare_opts_t *cmp_opts,
                       callers_options_t *call_options, const char **out_path, const char **cost_path, const char **error) {
    memset(opts, 0, sizeof *opts);
    memset(cmp_opts, 0, sizeof *cmp_opts);
    memset(call_options, 0, sizeof *call_options);
    opts->arch = PROMISE_ARCH;
    cmp_opts->arch = PROMISE_ARCH;
    *is_compare = false;
    *out_path = NULL;
    *cost_path = NULL;
    bool has_unwind = false;
    bool has_old_unwind = false;
    bool has_new_unwind = false;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--compare") == 0 && i + 2 < argc) {
            *is_compare = true;
            cmp_opts->old_path = argv[++i];
            cmp_opts->new_path = argv[++i];
        } else if (strcmp(argv[i], "--source") == 0 || strcmp(argv[i], "--source-path") == 0) {
            if (!parse_source_args(argc, argv, &i, error)) {
                if (*error == NULL) {
                    *error = "missing source argument";
                }
                return false;
            }
        } else if (strcmp(argv[i], "--cbmc") == 0 && i + 1 < argc) {
            opts->cbmc_path = argv[++i];
            cmp_opts->cbmc_path = opts->cbmc_path;
        } else if (strcmp(argv[i], "--cpp") == 0 && i + 1 < argc) {
            opts->cpp_path = argv[++i];
            cmp_opts->cpp_path = opts->cpp_path;
        } else if (strcmp(argv[i], "--sysroot") == 0 && i + 1 < argc) {
            opts->sysroot = argv[++i];
        } else if (strcmp(argv[i], "--input") == 0 && i + 1 < argc) {
            opts->input_path = argv[++i];
        } else if (strcmp(argv[i], "--test-input") == 0 && i + 1 < argc) {
            opts->test_input_path = argv[++i];
            cmp_opts->test_input_path = opts->test_input_path;
        } else if (strcmp(argv[i], "--check-pair") == 0) {
            cmp_opts->check_pair = true;
        } else if (strcmp(argv[i], "--unwind") == 0 && i + 1 < argc) {
            if (!parse_positive_u32(argv[++i], &opts->unwind)) {
                return false;
            }
            has_unwind = true;
        } else if (strcmp(argv[i], "--old-unwind") == 0 && i + 1 < argc) {
            if (!parse_positive_u32(argv[++i], &cmp_opts->old_unwind)) {
                return false;
            }
            has_old_unwind = true;
        } else if (strcmp(argv[i], "--new-unwind") == 0 && i + 1 < argc) {
            if (!parse_positive_u32(argv[++i], &cmp_opts->new_unwind)) {
                return false;
            }
            has_new_unwind = true;
        } else if (strcmp(argv[i], "--function") == 0 && i + 1 < argc) {
            cmp_opts->only_function = argv[++i];
        } else if (strcmp(argv[i], "--out") == 0 && i + 1 < argc) {
            *out_path = argv[++i];
        } else if (strcmp(argv[i], "--cost") == 0 && i + 1 < argc) {
            *cost_path = argv[++i];
        } else if (strcmp(argv[i], "--arch") == 0 && i + 1 < argc) {
            opts->arch = argv[++i];
            cmp_opts->arch = opts->arch;
        } else if (strcmp(argv[i], "--callers") == 0) {
            call_options->enabled = true;
        } else if (strcmp(argv[i], "--every-caller") == 0) {
            call_options->every_caller = true;
        } else if ((strcmp(argv[i], "--promise") == 0 || strcmp(argv[i], "--promise-here") == 0) && i + 1 < argc) {
            if (call_options->promise_file_count >= CALLERS_MAX_PROMISE_FILES) {
                return false;
            }
            call_options->is_promised_here[call_options->promise_file_count] = strcmp(argv[i], "--promise-here") == 0;
            call_options->promise_files[call_options->promise_file_count++] = argv[++i];
        } else {
            return false;
        }
    }
    if (*is_compare && promise_sources_active()->count > 0U) {
        *error = "compare mode does not accept --source";
        return false;
    }
    if (opts->sysroot == NULL) {
        return false;
    }
    if (*is_compare) {
        if (call_options->enabled || call_options->every_caller || call_options->promise_file_count > 0U) {
            return false;
        }
        return cmp_opts->cbmc_path != NULL && cmp_opts->cpp_path != NULL && cmp_opts->old_path != NULL &&
               cmp_opts->new_path != NULL && has_old_unwind && has_new_unwind && opts->input_path == NULL &&
               !has_unwind && *out_path != NULL && (!cmp_opts->check_pair || opts->test_input_path != NULL);
    }
    if (!promise_sources_finish_names(promise_sources_active(), error)) {
        return false;
    }
    if (call_options->enabled) {
        if (opts->input_path != NULL || opts->test_input_path != NULL || cmp_opts->only_function != NULL ||
            cmp_opts->check_pair || has_old_unwind || has_new_unwind) {
            *error = "callers mode does not accept proof or compare inputs";
            return false;
        }
        return opts->cbmc_path != NULL && opts->cpp_path != NULL && call_options->every_caller &&
               call_options->promise_file_count > 0U && has_unwind && *out_path != NULL;
    }
    if (call_options->every_caller || call_options->promise_file_count > 0U) {
        *error = "--every-caller, --promise and --promise-here require --callers";
        return false;
    }
    return opts->cbmc_path != NULL && opts->cpp_path != NULL && opts->input_path != NULL &&
           opts->test_input_path != NULL && has_unwind && !has_old_unwind && !has_new_unwind &&
           cmp_opts->only_function == NULL && !cmp_opts->check_pair && *out_path != NULL;
}

static bool read_file_into(const char *path, char *buf, size_t cap, size_t *out_len) {
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return false;
    }
    size_t total = 0U;
    for (;;) {
        size_t got = fread(buf + total, 1U, cap - total, file);
        total += got;
        if (got == 0U) {
            break;
        }
        if (total == cap) {
            int extra = fgetc(file);
            if (extra != EOF) {
                (void)fclose(file);
                return false;
            }
            break;
        }
    }
    bool ok = ferror(file) == 0;
    if (fclose(file) != 0 || !ok) {
        return false;
    }
    system_regions_settle(buf, total);
    *out_len = total;
    return true;
}

static bool begin_headers(const promise_opts_t *opts, const char *const first[3], const callers_options_t *call_options,
                          const char **error) {
    static const char *paths[PROMISE_SOURCE_MAX + CALLERS_MAX_PROMISE_FILES + 4U];
    uint32_t count = 0U;
    for (uint32_t idx = 0U; idx < call_options->promise_file_count; idx++) {
        paths[count++] = call_options->promise_files[idx];
    }
    for (uint32_t idx = 0U; idx < 3U; idx++) {
        if (first[idx] != NULL) {
            paths[count++] = first[idx];
        }
    }
    const promise_source_list_t *list = promise_sources_active();
    for (uint32_t idx = 0U; idx < list->count; idx++) {
        paths[count++] = list->items[idx].file_path;
    }
    return system_text_begin(opts, paths, count, error);
}

static bool read_input(const char *path, size_t *out_len) {
    return read_file_into(path, g_input_buf, sizeof g_input_buf, out_len);
}

static int check_compare_test_input(const compare_opts_t *opts, size_t new_len) {
    if (opts->test_input_path == NULL) {
        return 0;
    }
    size_t test_len = 0U;
    const char *error = NULL;
    if (!read_file_into(opts->test_input_path, g_harness_buf, sizeof g_harness_buf, &test_len)) {
        (void)fprintf(stderr, "promise: cannot read %s: %s\n", opts->test_input_path, strerror(errno));
        return 2;
    }
    if (!promise_check_pragmas(g_new_input_buf, new_len, &error) ||
        !promise_check_pragmas(g_harness_buf, test_len, &error) ||
        !promise_check_no_reserved_names(g_new_input_buf, new_len, &error) ||
        !promise_verify_prove_test_equiv(g_new_input_buf, new_len, g_harness_buf, test_len, &error)) {
        (void)fprintf(stderr, "promise: no verdict: %s\n", error != NULL ? error : "unknown error");
        return 2;
    }
    if (two_texts_line(g_harness_buf, test_len) != 0U && two_texts_line(g_new_input_buf, new_len) == 0U) {
        (void)fputs("promise: no verdict: the test text differs between a program and a shared object, and the proof text does not\n", stderr);
        return 2;
    }
    return 0;
}

static int write_cost_or_fail(void) {
    if (promise_cost_write()) {
        return 0;
    }
    (void)fputs("promise: cannot write cost file\n", stderr);
    return 2;
}

static int run_compare_mode(const compare_opts_t *opts, const char *out_path) {
    size_t old_len = 0U;
    size_t new_len = 0U;
    if (!read_file_into(opts->old_path, g_input_buf, sizeof g_input_buf, &old_len)) {
        (void)fprintf(stderr, "promise: cannot read %s: %s\n", opts->old_path, strerror(errno));
        return 2;
    }
    if (!read_file_into(opts->new_path, g_new_input_buf, sizeof g_new_input_buf, &new_len)) {
        (void)fprintf(stderr, "promise: cannot read %s: %s\n", opts->new_path, strerror(errno));
        return 2;
    }
    int test_rc = check_compare_test_input(opts, new_len);
    if (test_rc != 0) {
        return test_rc;
    }
    if (opts->check_pair) {
        return write_cost_or_fail();
    }
    uint32_t count = 0U;
    const char *error = NULL;
    char err_tail[PROMISE_STDERR_LIMIT_BYTES];
    err_tail[0] = '\0';
    if (!compare_run(opts, g_input_buf, old_len, g_new_input_buf, new_len, g_cmp_entries, &count, &error, err_tail,
                     sizeof err_tail)) {
        (void)fprintf(stderr, "promise: compare failed: %s\n", error != NULL ? error : "unknown error");
        if (err_tail[0] != '\0') {
            (void)fprintf(stderr, "%s\n", err_tail);
        }
        return 2;
    }
    compare_verdict_t verdict = compare_overall_verdict(g_cmp_entries, count);
    int cost_rc = write_cost_or_fail();
    if (cost_rc != 0) {
        return cost_rc;
    }
    promise_compare_output_t output = {out_path, opts};
    if (!promise_write_compare_result(&output, g_cmp_entries, count, verdict)) {
        (void)fprintf(stderr, "promise: cannot write %s\n", out_path);
        return 2;
    }
    (void)fprintf(stderr, "promise: compare %s (%u promise%s, old unwind %u, new unwind %u)\n",
                  compare_verdict_name(verdict), count, count == 1U ? "" : "s", opts->old_unwind, opts->new_unwind);
    return (verdict == CMP_KEPT || verdict == CMP_NEW) ? 0 : 1;
}

static bool build_prove_program(const char *prove_src, size_t prove_len, char names[][PROMISE_NAME_MAX], uint32_t count,
                                char temp_path[PROMISE_PATH_MAX], const char **error) {
    promise_outbuf_t out = {g_harness_buf, sizeof g_harness_buf - 1U, 0U, false};
    if (!promise_outbuf_append(&out, prove_src, prove_len) ||
        !promise_outbuf_printf(&out, "\n# 1 \"%s\"\n", PROMISE_HARNESS_FILE)) {
        *error = "combined prove file exceeds buffer limit";
        return false;
    }
    for (uint32_t i = 0U; i < count; i++) {
        const char *f = names[i];
        if (!promise_outbuf_printf(&out, "void ctest_prove_%s(void) {\n", f) ||
            !promise_outbuf_printf(&out, "    struct %s_given given;\n", f) ||
            !promise_outbuf_printf(&out, "    struct %s_got got;\n", f) ||
            !promise_outbuf_printf(&out, "    _Bool _cg_req = %s_requires(&given);\n", f) ||
            !promise_outbuf_puts(&out, "    __CPROVER_assume(_cg_req);\n") ||
            !promise_outbuf_printf(&out, "    %s_run(&given, &got);\n", f) ||
            !promise_outbuf_printf(&out, "    _Bool _cg_ens = %s_ensures(&given, &got);\n", f) ||
            !promise_outbuf_printf(&out, "    __CPROVER_assert(_cg_ens, \"%s keeps its promise\");\n", f) ||
            !promise_outbuf_puts(&out, "}\n") ||
            !promise_outbuf_printf(&out, "void ctest_meets_%s(void) {\n", f) ||
            !promise_outbuf_printf(&out, "    struct %s_given given;\n", f) ||
            !promise_outbuf_printf(&out, "    _Bool _cg_req = %s_requires(&given);\n", f) ||
            !promise_outbuf_puts(&out, "    __CPROVER_assume(_cg_req);\n") ||
            !promise_outbuf_printf(&out, "    __CPROVER_assert(0, \"%s reached\");\n", f) ||
            !promise_outbuf_puts(&out, "}\n")) {
            *error = "combined prove file exceeds buffer limit";
            return false;
        }
    }
    return promise_write_temp_file(out.buf, out.len, temp_path, error);
}

/* The prover reads the text with the changes of text_patch.h. The guards go on with the text as it is written. */
static bool change_texts(size_t input_len, uint32_t count, char temp_path[PROMISE_PATH_MAX], const char **error) {
    if (!open_values_write_model(error) || !text_patch_sources(1U, error)) {
        return false;
    }
    if (!text_patch_needed(0U)) {
        return true;
    }
    (void)unlink(temp_path);
    temp_path[0] = '\0';
    memcpy(g_new_input_buf, g_input_buf, input_len);
    return text_patch_apply(0U, g_new_input_buf, &input_len, sizeof g_new_input_buf, error) &&
           build_prove_program(g_new_input_buf, input_len, g_names, count, temp_path, error);
}

/* The prover and the compiler may read this text as two programs: a result of its own, and no proof. */
static int write_refusal(const promise_opts_t *opts, const char *out_path) {
    if (write_cost_or_fail() != 0) {
        return 2;
    }
    promise_output_t output = {out_path, opts->arch, opts->unwind};
    if (!promise_write_refused(&output)) {
        (void)fprintf(stderr, "promise: cannot write %s\n", out_path);
        return 2;
    }
    const promise_refusal_t *refusal = promise_refusal();
    (void)fprintf(stderr, "promise: refused: %s:%u: %s. Instead: %s.\n", refusal->file, refusal->line, refusal->what,
                  refusal->instead);
    return 1;
}

static promise_verdict_t overall_verdict(const promise_entry_t *entries, uint32_t count) {
    bool has_bounded = false;
    bool has_vacuous = false;
    for (uint32_t idx = 0U; idx < count; idx++) {
        if (entries[idx].verdict == PROMISE_VIOLATED) {
            return PROMISE_VIOLATED;
        }
        if (entries[idx].verdict == PROMISE_BOUNDED) {
            has_bounded = true;
        } else if (entries[idx].verdict == PROMISE_VACUOUS) {
            has_vacuous = true;
        }
    }
    if (has_bounded) {
        return PROMISE_BOUNDED;
    }
    if (has_vacuous) {
        return PROMISE_VACUOUS;
    }
    return PROMISE_PROVED;
}

int main(int argc, char **argv) {
    bool is_compare = false;
    promise_opts_t opts;
    compare_opts_t cmp_opts;
    callers_options_t call_options;
    const char *out_path = NULL;
    const char *cost_path = NULL;
    const char *parse_error = NULL;
    if (!parse_args(argc, argv, &is_compare, &opts, &cmp_opts, &call_options, &out_path, &cost_path, &parse_error)) {
        if (parse_error != NULL) {
            (void)fprintf(stderr, "promise: no verdict: %s\n", parse_error);
        } else {
            (void)fputs("usage: run --cbmc PATH --cpp PATH --sysroot DIR --input FILE.i --test-input TEST.i --unwind N --out FILE\n"
                        "       [--arch ARCH] [--cost FILE] [--source FILE.i [--source-path PATH]]...\n"
                        "       run --compare OLD.i NEW.i --cbmc PATH --cpp PATH --sysroot DIR --old-unwind N --new-unwind M --out FILE\n"
                        "       [--arch ARCH] [--cost FILE] [--function NAME]\n"
                        "       run --callers --every-caller (--promise | --promise-here) FILE.i...\n"
                        "       --cbmc PATH --cpp PATH --sysroot DIR --source FILE.i --source-path PATH --unwind N --out FILE [--cost FILE]\n",
                        stderr);
        }
        return 2;
    }
    promise_cost_begin(cost_path);
    if (call_options.enabled) {
        promise_stdout_limit_set(PROMISE_CALLERS_OUTPUT_LIMIT_BYTES);
    }
    const char *error = NULL;
    promise_cpp_env_t cpp_env;
    if (!promise_cpp_setup(opts.cpp_path, opts.sysroot, &cpp_env, &error)) {
        (void)fprintf(stderr, "promise: no verdict: %s\n", error);
        return 2;
    }
    if (!promise_cpp_probe(&cpp_env, &error)) {
        promise_cpp_cleanup(&cpp_env);
        (void)fprintf(stderr, "promise: no verdict: %s\n", error);
        return 2;
    }
    opts.cbmc_env = cpp_env.envp;
    cmp_opts.cbmc_env = cpp_env.envp;
    int rc = 2;
    char temp_path[PROMISE_PATH_MAX];
    temp_path[0] = '\0';
    const char *proof_paths[3] = {opts.input_path, opts.test_input_path, NULL};
    const char *compare_paths[3] = {cmp_opts.old_path, cmp_opts.new_path, cmp_opts.test_input_path};
    if (!begin_headers(&opts, is_compare ? compare_paths : proof_paths, &call_options, &error)) {
        (void)fprintf(stderr, "promise: no verdict: %s\n", error);
        promise_cpp_cleanup(&cpp_env);
        return 2;
    }
    if (is_compare) {
        rc = run_compare_mode(&cmp_opts, out_path);
        promise_cpp_cleanup(&cpp_env);
        return rc;
    }
    if (call_options.enabled) {
        promise_run_set_proof();
        rc = promise_module_callers_run(&opts, &call_options, out_path);
        text_patch_cleanup();
        open_values_cleanup();
        int call_cost_rc = write_cost_or_fail();
        rc = call_cost_rc != 0 ? call_cost_rc : rc;
        if (rc != 2) {
            promise_refusal_print_rules();
        }
        promise_cpp_cleanup(&cpp_env);
        return rc;
    }
    promise_run_set_proof();
    size_t input_len = 0U;
    if (!read_input(opts.input_path, &input_len)) {
        (void)fprintf(stderr, "promise: cannot read %s: %s\n", opts.input_path, strerror(errno));
        goto cleanup;
    }
    size_t test_len = 0U;
    if (!read_file_into(opts.test_input_path, g_new_input_buf, sizeof g_new_input_buf, &test_len)) {
        (void)fprintf(stderr, "promise: cannot read %s: %s\n", opts.test_input_path, strerror(errno));
        goto cleanup;
    }
    if (!promise_check_pragmas(g_input_buf, input_len, &error)) {
        (void)fprintf(stderr, "promise: no verdict: %s\n", error);
        goto cleanup;
    }
    if (!promise_check_pragmas(g_new_input_buf, test_len, &error)) {
        (void)fprintf(stderr, "promise: no verdict: %s\n", error);
        goto cleanup;
    }
    if (!promise_check_no_reserved_names(g_input_buf, input_len, &error)) {
        (void)fprintf(stderr, "promise: no verdict: %s\n", error);
        goto cleanup;
    }
    if (!promise_verify_prove_test_equiv(g_input_buf, input_len, g_new_input_buf, test_len, &error)) {
        (void)fprintf(stderr, "promise: no verdict: %s\n", error);
        goto cleanup;
    }
    if (two_texts_line(g_new_input_buf, test_len) != 0U) {
        two_texts_refuse(g_new_input_buf, test_len, 0U, opts.test_input_path);
    }
    if (!promise_sources_check(g_input_buf, input_len, &error)) {
        (void)fprintf(stderr, "promise: no verdict: %s\n", error);
        goto cleanup;
    }
    promise_guard_set_source(g_input_buf, input_len);
    uint32_t count = 0U;
    if (!promise_discover(g_input_buf, input_len, g_names, &count, &error) ||
        !promise_agree_tokens(g_input_buf, input_len, opts.input_path, &error) ||
        !every_word_check(g_input_buf, input_len, opts.input_path, &(promised_names_t){g_names, count}, &error)) {
        (void)fprintf(stderr, "promise: no verdict: %s\n", error);
        goto cleanup;
    }
    if (promise_refusal()->active) {
        rc = write_refusal(&opts, out_path);
        goto cleanup;
    }
    if (!build_prove_program(g_input_buf, input_len, g_names, count, temp_path, &error)) {
        (void)fprintf(stderr, "promise: no verdict: %s\n", error);
        goto cleanup;
    }
    promise_opts_t cbmc_opts = opts;
    cbmc_opts.input_path = temp_path;
    char err_tail[PROMISE_STDERR_LIMIT_BYTES];
    err_tail[0] = '\0';
    if (!promise_audit_symbols(&cbmc_opts, &error, err_tail, sizeof err_tail)) {
        (void)fprintf(stderr, "promise: no verdict: %s\n", error);
        if (err_tail[0] != '\0') {
            (void)fprintf(stderr, "%s\n", err_tail);
        }
        goto cleanup;
    }
    if (!promise_agree_proof(&opts, g_names, count, &error)) {
        (void)fprintf(stderr, "promise: no verdict: %s\n", error);
        goto cleanup;
    }
    if (!promise_refusal()->active && !change_texts(input_len, count, temp_path, &error)) {
        (void)fprintf(stderr, "promise: no verdict: %s\n", error);
        goto cleanup;
    }
    for (uint32_t i = 0; i < count; i++) {
        err_tail[0] = '\0';
        if (!promise_guard_one(&cbmc_opts, g_names[i], &error, err_tail, sizeof err_tail)) {
            (void)fprintf(stderr, "promise: no verdict for %s: %s\n", g_names[i], error);
            if (err_tail[0] != '\0') {
                (void)fprintf(stderr, "%s\n", err_tail);
            }
            goto cleanup;
        }
    }
    if (promise_refusal()->active) {
        rc = write_refusal(&opts, out_path);
        goto cleanup;
    }
    for (uint32_t i = 0; i < count; i++) {
        err_tail[0] = '\0';
        if (!promise_check_one(&cbmc_opts, g_names[i], &g_entries[i], &error, err_tail, sizeof err_tail)) {
            (void)fprintf(stderr, "promise: no verdict for %s: %s\n", g_names[i], error);
            if (err_tail[0] != '\0') {
                (void)fprintf(stderr, "%s\n", err_tail);
            }
            goto cleanup;
        }
    }
    promise_verdict_t verdict = overall_verdict(g_entries, count);
    rc = write_cost_or_fail();
    if (rc != 0) {
        goto cleanup;
    }
    promise_output_t output = {out_path, opts.arch, opts.unwind};
    if (!promise_write_result(&output, g_entries, count, verdict)) {
        (void)fprintf(stderr, "promise: cannot write %s\n", out_path);
        rc = 2;
        goto cleanup;
    }
    (void)fprintf(stderr, "promise: %s (%u promise%s, unwind %u)\n", promise_verdict_name(verdict), count,
                  count == 1U ? "" : "s", opts.unwind);
    rc = (verdict == PROMISE_PROVED) ? 0 : 1;
cleanup:
    text_patch_cleanup();
    open_values_cleanup();
    if (temp_path[0] != '\0') {
        (void)unlink(temp_path);
    }
    promise_cpp_cleanup(&cpp_env);
    return rc;
}
