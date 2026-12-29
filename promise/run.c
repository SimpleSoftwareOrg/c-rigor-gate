/* The gate's bounded prover runner for `c_promise` with `prove = True` (docs/promise.md).
 *
 *   run --cbmc PATH --cpp PATH --sysroot DIR --input FILE.i --test-input TEST.i --unwind N --out FILE [--arch ARCH]
 *   run --compare OLD.i NEW.i --cbmc PATH --cpp PATH --sysroot DIR --old-unwind N --new-unwind M --out FILE [--arch ARCH] [--function NAME]
 *
 * Proof mode checks that FILE.i and TEST.i match outside PROMISE and CTEST_SUITE, refuses reserved runner names,
 * writes the harness functions itself, checks the goto program for unauthorized ASSUME instructions, runs CBMC on
 * each promise with every check enabled, and writes one line of canonical JSON (schema promise-proof/1).
 * Compare mode asks whether NEW weakens OLD within the OLD unwind bound (schema promise-compare/1).
 * Exit 0: every promise is `proved` (or `kept`/`new`). 1: another verdict. 2: no verdict, and no file. */
#include "cbmc.h"
#include "compare.h"
#include "guard.h"
#include "limits.h"
#include "rename.h"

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

static bool parse_args(int argc, char **argv, bool *is_compare, promise_opts_t *opts, compare_opts_t *cmp_opts,
                       const char **out_path) {
    memset(opts, 0, sizeof *opts);
    memset(cmp_opts, 0, sizeof *cmp_opts);
    opts->arch = PROMISE_ARCH;
    cmp_opts->arch = PROMISE_ARCH;
    *is_compare = false;
    *out_path = NULL;
    bool has_unwind = false;
    bool has_old_unwind = false;
    bool has_new_unwind = false;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--compare") == 0 && i + 2 < argc) {
            *is_compare = true;
            cmp_opts->old_path = argv[++i];
            cmp_opts->new_path = argv[++i];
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
        } else if (strcmp(argv[i], "--arch") == 0 && i + 1 < argc) {
            opts->arch = argv[++i];
            cmp_opts->arch = opts->arch;
        } else {
            return false;
        }
    }
    if (opts->sysroot == NULL) {
        return false;
    }
    if (*is_compare) {
        return cmp_opts->cbmc_path != NULL && cmp_opts->cpp_path != NULL && cmp_opts->old_path != NULL &&
               cmp_opts->new_path != NULL && has_old_unwind && has_new_unwind && opts->input_path == NULL &&
               !has_unwind && *out_path != NULL && (!cmp_opts->check_pair || opts->test_input_path != NULL);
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
    *out_len = total;
    return true;
}

static bool read_input(const char *path, size_t *out_len) {
    return read_file_into(path, g_input_buf, sizeof g_input_buf, out_len);
}

static void write_json_string(FILE *out, const char *text) {
    (void)fputc('"', out);
    for (size_t i = 0; text[i] != '\0'; i++) {
        unsigned char ch = (unsigned char)text[i];
        if (ch == '"' || ch == '\\') {
            (void)fputc('\\', out);
            (void)fputc((int)ch, out);
        } else if (ch == '\n') {
            (void)fputs("\\n", out);
        } else if (ch == '\r') {
            (void)fputs("\\r", out);
        } else if (ch == '\t') {
            (void)fputs("\\t", out);
        } else if (ch < 0x20U) {
            (void)fprintf(out, "\\u%04x", (unsigned)ch);
        } else {
            (void)fputc((int)ch, out);
        }
    }
    (void)fputc('"', out);
}

static void write_fields(FILE *out, const promise_field_t *fields, uint32_t count) {
    (void)fputc('{', out);
    for (uint32_t i = 0; i < count; i++) {
        if (i > 0U) {
            (void)fputc(',', out);
        }
        write_json_string(out, fields[i].name);
        (void)fputc(':', out);
        (void)fputs(fields[i].json_value, out);
    }
    (void)fputc('}', out);
}

static promise_verdict_t overall_verdict(const promise_entry_t *entries, uint32_t count) {
    bool has_bounded = false;
    bool has_vacuous = false;
    for (uint32_t i = 0; i < count; i++) {
        if (entries[i].verdict == PROMISE_VIOLATED) {
            return PROMISE_VIOLATED;
        }
        if (entries[i].verdict == PROMISE_BOUNDED) {
            has_bounded = true;
        } else if (entries[i].verdict == PROMISE_VACUOUS) {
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

static bool write_result(const char *path, const promise_opts_t *opts, const promise_entry_t *entries, uint32_t count,
                         promise_verdict_t verdict) {
    FILE *out = fopen(path, "w");
    if (out == NULL) {
        return false;
    }
    (void)fputs("{\"bounds\":{\"arch\":", out);
    write_json_string(out, opts->arch);
    (void)fprintf(out, ",\"unwind\":%u},\"limits\":{\"memory_bytes\":%lu,\"time_s\":%u},\"promises\":[",
                  opts->unwind, (unsigned long)PROMISE_MEMORY_LIMIT_BYTES, PROMISE_TIME_LIMIT_S);
    for (uint32_t i = 0; i < count; i++) {
        const promise_entry_t *entry = &entries[i];
        if (i > 0U) {
            (void)fputc(',', out);
        }
        (void)fputc('{', out);
        if (entry->verdict == PROMISE_VIOLATED) {
            (void)fputs("\"given\":", out);
            write_fields(out, entry->given, entry->given_count);
            (void)fputs(",\"got\":", out);
            write_fields(out, entry->got, entry->got_count);
            (void)fputs(",\"name\":", out);
            write_json_string(out, entry->name);
            (void)fputs(",\"property\":", out);
            write_json_string(out, entry->property);
            (void)fprintf(out, ",\"verdict\":\"%s\"", promise_verdict_name(entry->verdict));
        } else if (entry->verdict == PROMISE_BOUNDED) {
            (void)fputs("\"name\":", out);
            write_json_string(out, entry->name);
            (void)fputs(",\"property\":", out);
            write_json_string(out, entry->property);
            (void)fprintf(out, ",\"verdict\":\"%s\"", promise_verdict_name(entry->verdict));
        } else {
            (void)fputs("\"name\":", out);
            write_json_string(out, entry->name);
            (void)fprintf(out, ",\"verdict\":\"%s\"", promise_verdict_name(entry->verdict));
        }
        (void)fputc('}', out);
    }
    (void)fprintf(out, "],\"schema\":\"promise-proof/1\",\"verdict\":\"%s\"}\n", promise_verdict_name(verdict));
    bool ok = ferror(out) == 0;
    return fclose(out) == 0 && ok;
}

static bool write_compare_result(const char *path, const compare_opts_t *opts, const compare_entry_t *entries,
                                 uint32_t count, compare_verdict_t verdict) {
    FILE *out = fopen(path, "w");
    if (out == NULL) {
        return false;
    }
    (void)fputs("{\"bounds\":{\"arch\":", out);
    write_json_string(out, opts->arch);
    (void)fprintf(out, ",\"new_unwind\":%u,\"old_unwind\":%u},\"limits\":{\"memory_bytes\":%lu,\"time_s\":%u},\"promises\":[",
                  opts->new_unwind, opts->old_unwind, (unsigned long)PROMISE_MEMORY_LIMIT_BYTES, PROMISE_TIME_LIMIT_S);
    for (uint32_t i = 0U; i < count; i++) {
        const compare_entry_t *entry = &entries[i];
        bool first = true;
        if (i > 0U) {
            (void)fputc(',', out);
        }
        (void)fputc('{', out);
        if (entry->failed[0] != '\0') {
            (void)fputs("\"failed\":", out);
            write_json_string(out, entry->failed);
            first = false;
        }
        if (entry->failed[0] != '\0') {
            if (!first) {
                (void)fputc(',', out);
            }
            (void)fputs("\"given\":", out);
            write_fields(out, entry->given, entry->given_count);
            first = false;
        }
        if (strcmp(entry->failed, "B") == 0) {
            (void)fputs(",\"got\":", out);
            write_fields(out, entry->got, entry->got_count);
        }
        if (!first) {
            (void)fputc(',', out);
        }
        (void)fputs("\"name\":", out);
        write_json_string(out, entry->name);
        if (entry->property[0] != '\0') {
            (void)fputs(",\"property\":", out);
            write_json_string(out, entry->property);
        }
        if (entry->reason[0] != '\0') {
            (void)fputs(",\"reason\":", out);
            write_json_string(out, entry->reason);
        }
        (void)fprintf(out, ",\"verdict\":\"%s\"}", compare_verdict_name(entry->verdict));
    }
    (void)fprintf(out, "],\"schema\":\"promise-compare/1\",\"verdict\":\"%s\"}\n", compare_verdict_name(verdict));
    bool ok = ferror(out) == 0;
    return fclose(out) == 0 && ok;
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
    return 0;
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
        return 0;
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
    if (!write_compare_result(out_path, opts, g_cmp_entries, count, verdict)) {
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

int main(int argc, char **argv) {
    bool is_compare = false;
    promise_opts_t opts;
    compare_opts_t cmp_opts;
    const char *out_path = NULL;
    if (!parse_args(argc, argv, &is_compare, &opts, &cmp_opts, &out_path)) {
        (void)fputs("usage: run --cbmc PATH --cpp PATH --sysroot DIR --input FILE.i --test-input TEST.i --unwind N --out FILE [--arch ARCH]\n"
                    "       run --compare OLD.i NEW.i --cbmc PATH --cpp PATH --sysroot DIR --old-unwind N --new-unwind M --out FILE [--arch ARCH] [--function NAME]\n",
                    stderr);
        return 2;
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
    if (is_compare) {
        rc = run_compare_mode(&cmp_opts, out_path);
        promise_cpp_cleanup(&cpp_env);
        return rc;
    }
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
    promise_guard_set_source(g_input_buf, input_len);
    uint32_t count = 0U;
    if (!promise_discover(g_input_buf, input_len, g_names, &count, &error)) {
        (void)fprintf(stderr, "promise: no verdict: %s\n", error);
        goto cleanup;
    }
    if (!build_prove_program(g_input_buf, input_len, g_names, count, temp_path, &error)) {
        (void)fprintf(stderr, "promise: no verdict: %s\n", error);
        goto cleanup;
    }
    promise_opts_t cbmc_opts = opts;
    cbmc_opts.input_path = temp_path;
    char err_tail[PROMISE_STDERR_LIMIT_BYTES];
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
    if (!write_result(out_path, &opts, g_entries, count, verdict)) {
        (void)fprintf(stderr, "promise: cannot write %s\n", out_path);
        goto cleanup;
    }
    (void)fprintf(stderr, "promise: %s (%u promise%s, unwind %u)\n", promise_verdict_name(verdict), count,
                  count == 1U ? "" : "s", opts.unwind);
    rc = (verdict == PROMISE_PROVED) ? 0 : 1;
cleanup:
    if (temp_path[0] != '\0') {
        (void)unlink(temp_path);
    }
    promise_cpp_cleanup(&cpp_env);
    return rc;
}
