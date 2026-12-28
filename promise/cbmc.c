/* Discovers PROMISE definitions and runs CBMC with all checks enabled, parsing JSON output strictly. */
#define _POSIX_C_SOURCE 200809L
#include "cbmc.h"
#include "guard.h"
#include "json.h"
#include "spawn.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static char g_stdout_buf[PROMISE_OUTPUT_LIMIT_BYTES];
static char g_stderr_buf[PROMISE_STDERR_LIMIT_BYTES];
static char g_cbmc_error[PROMISE_REASON_MAX + 64];

const char *promise_verdict_name(promise_verdict_t verdict) {
    static const char *const names[] = {"proved", "violated", "bounded", "vacuous"};
    return names[verdict];
}

static bool is_ident_start(char ch) {
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || ch == '_';
}

static bool is_ident_char(char ch) {
    return is_ident_start(ch) || (ch >= '0' && ch <= '9');
}

static bool is_space(char ch) {
    return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n' || ch == '\f' || ch == '\v';
}

static int cmp_names(const void *left, const void *right) {
    return strcmp((const char *)left, (const char *)right);
}

static int cmp_fields(const void *left, const void *right) {
    const promise_field_t *fa = (const promise_field_t *)left;
    const promise_field_t *fb = (const promise_field_t *)right;
    return strcmp(fa->name, fb->name);
}

static void skip_c_ws(const char *src, size_t len, size_t *pos) {
    while (*pos < len && is_space(src[*pos])) {
        (*pos)++;
    }
}

static bool match_word(const char *src, size_t len, size_t pos, const char *word) {
    size_t wlen = strlen(word);
    if (pos + wlen > len) {
        return false;
    }
    if (memcmp(src + pos, word, wlen) != 0) {
        return false;
    }
    if (pos + wlen < len && is_ident_char(src[pos + wlen])) {
        return false;
    }
    return true;
}

static bool has_name(char names[][PROMISE_NAME_MAX], uint32_t count, const char *target) {
    for (uint32_t i = 0; i < count; i++) {
        if (strcmp(names[i], target) == 0) {
            return true;
        }
    }
    return false;
}

static bool try_parse_marker(const char *src, size_t len, size_t pos, char *out_name) {
    if (!match_word(src, len, pos, "extern")) {
        return false;
    }
    pos += 6U;
    skip_c_ws(src, len, &pos);
    if (!match_word(src, len, pos, "const")) {
        return false;
    }
    pos += 5U;
    skip_c_ws(src, len, &pos);
    if (!match_word(src, len, pos, "char")) {
        return false;
    }
    pos += 4U;
    skip_c_ws(src, len, &pos);
    static const char prefix[] = "ctest_promise_marker_";
    size_t plen = sizeof prefix - 1U;
    if (pos + plen >= len || memcmp(src + pos, prefix, plen) != 0) {
        return false;
    }
    pos += plen;
    if (!is_ident_start(src[pos])) {
        return false;
    }
    size_t start = pos;
    while (pos < len && is_ident_char(src[pos])) {
        pos++;
    }
    size_t nlen = pos - start;
    if (nlen == 0U || nlen >= PROMISE_NAME_MAX) {
        return false;
    }
    skip_c_ws(src, len, &pos);
    if (pos >= len || src[pos] != '[') {
        return false;
    }
    pos++;
    skip_c_ws(src, len, &pos);
    if (pos >= len || src[pos] != '1') {
        return false;
    }
    pos++;
    skip_c_ws(src, len, &pos);
    if (pos >= len || src[pos] != ']') {
        return false;
    }
    pos++;
    skip_c_ws(src, len, &pos);
    if (pos >= len || src[pos] != ';') {
        return false;
    }
    memcpy(out_name, src + start, nlen);
    out_name[nlen] = '\0';
    return true;
}

static void skip_literal(const char *src, size_t len, size_t *pos, char quote) {
    (*pos)++;
    while (*pos < len) {
        char ch = src[*pos];
        (*pos)++;
        if (ch == '\\' && *pos < len) {
            (*pos)++;
        } else if (ch == quote) {
            return;
        }
    }
}

char *promise_stdout_buf(void) {
    return g_stdout_buf;
}

size_t promise_stdout_cap(void) {
    return sizeof g_stdout_buf - 1U;
}

bool promise_discover(const char *source, size_t len, char names[][PROMISE_NAME_MAX], uint32_t *out_count,
                      const char **error) {
    return promise_discover_ex(source, len, false, names, out_count, error);
}

bool promise_discover_ex(const char *source, size_t len, bool allow_empty, char names[][PROMISE_NAME_MAX],
                         uint32_t *out_count, const char **error) {
    if (!promise_check_no_reserved_names(source, len, error)) {
        return false;
    }
    uint32_t count = 0U;
    bool line_start = true;
    size_t pos = 0U;
    while (pos < len) {
        char ch = source[pos];
        if (line_start && ch == '#') {
            while (pos < len && source[pos] != '\n') {
                pos++;
            }
            continue;
        }
        if (ch == '"' || ch == '\'') {
            skip_literal(source, len, &pos, ch);
            line_start = false;
            continue;
        }
        if (ch == '\n') {
            line_start = true;
            pos++;
            continue;
        }
        if (!is_space(ch)) {
            line_start = false;
        }
        if (ch == 'e' && (pos == 0U || !is_ident_char(source[pos - 1U]))) {
            char found[PROMISE_NAME_MAX];
            if (try_parse_marker(source, len, pos, found)) {
                if (!has_name(names, count, found)) {
                    if (count >= PROMISE_MAX_PROMISES) {
                        *error = "too many promises in one file";
                        return false;
                    }
                    memcpy(names[count++], found, PROMISE_NAME_MAX);
                }
            }
        }
        pos++;
    }
    if (count == 0U && !allow_empty) {
        *error = "no promises found in input";
        return false;
    }
    qsort(names, count, PROMISE_NAME_MAX, cmp_names);
    *out_count = count;
    return true;
}

static bool append_json_escaped(char *out, size_t cap, size_t *pos, const char *raw) {
    if (*pos + 2U >= cap) {
        return false;
    }
    out[(*pos)++] = '"';
    for (size_t i = 0; raw[i] != '\0'; i++) {
        unsigned char ch = (unsigned char)raw[i];
        if (ch == '"' || ch == '\\') {
            if (*pos + 4U >= cap) {
                return false;
            }
            out[(*pos)++] = '\\';
            out[(*pos)++] = (char)ch;
        } else if (ch == '\n' || ch == '\r' || ch == '\t') {
            if (*pos + 4U >= cap) {
                return false;
            }
            out[(*pos)++] = '\\';
            out[(*pos)++] = (ch == '\n') ? 'n' : (ch == '\r' ? 'r' : 't');
        } else if (ch < 0x20U) {
            if (*pos + 8U >= cap) {
                return false;
            }
            int wrote = snprintf(out + *pos, cap - *pos, "\\u%04x", (unsigned)ch);
            if (wrote < 0) {
                return false;
            }
            *pos += (size_t)wrote;
        } else {
            if (*pos + 3U >= cap) {
                return false;
            }
            out[(*pos)++] = (char)ch;
        }
    }
    out[(*pos)++] = '"';
    out[*pos] = '\0';
    return true;
}

static bool format_integer_data(const char *data, const char *type_name, char *out, size_t cap) {
    if (strcmp(type_name, "_Bool") == 0) {
        if (strcmp(data, "TRUE") == 0) {
            return snprintf(out, cap, "true") > 0;
        }
        if (strcmp(data, "FALSE") == 0) {
            return snprintf(out, cap, "false") > 0;
        }
    }
    if (strncmp(data, "/*enum*/", 8) == 0) {
        size_t pos = 0U;
        return append_json_escaped(out, cap, &pos, data + 8);
    }
    size_t idx = 0U;
    if (data[idx] == '-') {
        idx++;
    }
    size_t digit_start = idx;
    while (data[idx] >= '0' && data[idx] <= '9') {
        idx++;
    }
    if (idx > digit_start) {
        size_t num_len = idx;
        while (data[idx] == 'u' || data[idx] == 'U' || data[idx] == 'l' || data[idx] == 'L') {
            idx++;
        }
        if (data[idx] == '\0' && num_len < cap) {
            memcpy(out, data, num_len);
            out[num_len] = '\0';
            return true;
        }
    }
    size_t pos = 0U;
    return append_json_escaped(out, cap, &pos, data);
}

static bool format_value(const json_doc_t *doc, uint32_t val_id, char *out, size_t cap) {
    uint32_t name_id = json_obj_find(doc, val_id, "name");
    uint32_t data_id = json_obj_find(doc, val_id, "data");
    uint32_t type_id = json_obj_find(doc, val_id, "type");
    const json_node_t *data_node = json_get(doc, data_id);
    if (data_node != NULL && data_node->kind == JSON_STRING) {
        char data[PROMISE_VALUE_MAX];
        char type_name[PROMISE_NAME_MAX];
        type_name[0] = '\0';
        (void)json_copy_string(doc, data_node->val_off, data_node->val_len, data, sizeof data);
        const json_node_t *type_node = json_get(doc, type_id);
        if (type_node != NULL && type_node->kind == JSON_STRING) {
            (void)json_copy_string(doc, type_node->val_off, type_node->val_len, type_name, sizeof type_name);
        }
        if (name_id != JSON_NONE && json_str_equals(doc, name_id, "integer")) {
            return format_integer_data(data, type_name, out, cap);
        }
        size_t pos = 0U;
        return append_json_escaped(out, cap, &pos, data);
    }
    if (name_id != JSON_NONE && json_str_equals(doc, name_id, "struct")) {
        size_t pos = 0U;
        return append_json_escaped(out, cap, &pos, "<struct>");
    }
    if (name_id != JSON_NONE && json_str_equals(doc, name_id, "array")) {
        size_t pos = 0U;
        return append_json_escaped(out, cap, &pos, "<array>");
    }
    size_t pos = 0U;
    return append_json_escaped(out, cap, &pos, "<unknown>");
}

static void upsert_field(promise_field_t *fields, uint32_t *count, const char *name, const char *json_val) {
    if (strncmp(name, "$pad", 4) == 0) {
        return;
    }
    for (uint32_t i = 0; i < *count; i++) {
        if (strcmp(fields[i].name, name) == 0) {
            (void)snprintf(fields[i].json_value, PROMISE_VALUE_MAX, "%s", json_val);
            return;
        }
    }
    if (*count >= PROMISE_MAX_FIELDS) {
        return;
    }
    promise_field_t *slot = &fields[(*count)++];
    (void)snprintf(slot->name, PROMISE_NAME_MAX, "%s", name);
    (void)snprintf(slot->json_value, PROMISE_VALUE_MAX, "%s", json_val);
}

static void apply_struct_members(const json_doc_t *doc, uint32_t val_id, promise_field_t *fields, uint32_t *count) {
    uint32_t members_id = json_obj_find(doc, val_id, "members");
    const json_node_t *members = json_get(doc, members_id);
    if (members == NULL || members->kind != JSON_ARRAY) {
        return;
    }
    for (uint32_t elem = members->first_child; elem != JSON_NONE; elem = json_get(doc, elem)->next_sibling) {
        uint32_t mname_id = json_obj_find(doc, elem, "name");
        uint32_t mval_id = json_obj_find(doc, elem, "value");
        const json_node_t *mname = json_get(doc, mname_id);
        if (mname == NULL || mname->kind != JSON_STRING || mval_id == JSON_NONE) {
            continue;
        }
        char fname[PROMISE_NAME_MAX];
        char fval[PROMISE_VALUE_MAX];
        (void)json_copy_string(doc, mname->val_off, mname->val_len, fname, sizeof fname);
        if (format_value(doc, mval_id, fval, sizeof fval)) {
            upsert_field(fields, count, fname, fval);
        }
    }
}

void promise_extract_trace_values(const json_doc_t *doc, uint32_t prop_id, promise_entry_t *entry) {
    uint32_t trace_id = json_obj_find(doc, prop_id, "trace");
    const json_node_t *trace = json_get(doc, trace_id);
    if (trace == NULL || trace->kind != JSON_ARRAY) {
        return;
    }
    for (uint32_t step = trace->first_child; step != JSON_NONE; step = json_get(doc, step)->next_sibling) {
        uint32_t stype = json_obj_find(doc, step, "stepType");
        uint32_t atype = json_obj_find(doc, step, "assignmentType");
        if (!json_str_equals(doc, stype, "assignment") || !json_str_equals(doc, atype, "variable")) {
            continue;
        }
        uint32_t lhs_id = json_obj_find(doc, step, "lhs");
        uint32_t val_id = json_obj_find(doc, step, "value");
        const json_node_t *lhs_node = json_get(doc, lhs_id);
        if (lhs_node == NULL || lhs_node->kind != JSON_STRING || val_id == JSON_NONE) {
            continue;
        }
        char lhs[PROMISE_PROP_MAX];
        (void)json_copy_string(doc, lhs_node->val_off, lhs_node->val_len, lhs, sizeof lhs);
        if (strcmp(lhs, "given") == 0) {
            uint32_t vname = json_obj_find(doc, val_id, "name");
            if (json_str_equals(doc, vname, "struct")) {
                apply_struct_members(doc, val_id, entry->given, &entry->given_count);
            }
        } else if (strcmp(lhs, "got") == 0) {
            uint32_t vname = json_obj_find(doc, val_id, "name");
            if (json_str_equals(doc, vname, "struct")) {
                apply_struct_members(doc, val_id, entry->got, &entry->got_count);
            }
        } else if (strncmp(lhs, "given.", 6) == 0) {
            char fval[PROMISE_VALUE_MAX];
            if (format_value(doc, val_id, fval, sizeof fval)) {
                upsert_field(entry->given, &entry->given_count, lhs + 6, fval);
            }
        } else if (strncmp(lhs, "got.", 4) == 0) {
            char fval[PROMISE_VALUE_MAX];
            if (format_value(doc, val_id, fval, sizeof fval)) {
                upsert_field(entry->got, &entry->got_count, lhs + 4, fval);
            }
        }
    }
    qsort(entry->given, entry->given_count, sizeof(promise_field_t), cmp_fields);
    qsort(entry->got, entry->got_count, sizeof(promise_field_t), cmp_fields);
}

bool promise_is_unwind_failure(const json_doc_t *doc, uint32_t item_id) {
    uint32_t desc_id = json_obj_find(doc, item_id, "description");
    uint32_t prop_id = json_obj_find(doc, item_id, "property");
    return json_str_starts_with(doc, desc_id, "unwinding assertion") ||
           json_str_contains(doc, prop_id, ".unwind.");
}

bool promise_cpp_setup(const char *cpp_path, promise_cpp_env_t *env, const char **error) {
    memset(env, 0, sizeof *env);
    if (cpp_path == NULL || cpp_path[0] == '\0') {
        *error = "missing --cpp path";
        return false;
    }
    const char *tmpdir = getenv("TMPDIR");
    if (tmpdir == NULL || tmpdir[0] == '\0') {
        tmpdir = "/tmp";
    }
    char target_path[PROMISE_PATH_MAX];
    if (cpp_path[0] == '/') {
        if (strlen(cpp_path) >= sizeof target_path) {
            *error = "--cpp path too long";
            return false;
        }
        memcpy(target_path, cpp_path, strlen(cpp_path) + 1U);
    } else {
        char cwd[PROMISE_PATH_MAX];
        if (getcwd(cwd, sizeof cwd) == NULL) {
            *error = "cannot determine working directory for --cpp";
            return false;
        }
        int nw = snprintf(target_path, sizeof target_path, "%s/%s", cwd, cpp_path);
        if (nw < 0 || (size_t)nw >= sizeof target_path) {
            *error = "--cpp path too long";
            return false;
        }
    }
    int dw = snprintf(env->dir, sizeof env->dir, "%s/promise_cpp_XXXXXX", tmpdir);
    if (dw < 0 || (size_t)dw >= sizeof env->dir) {
        *error = "temporary directory path too long";
        return false;
    }
    if (mkdtemp(env->dir) == NULL) {
        *error = "cannot create temporary preprocessor directory";
        return false;
    }
    int lw = snprintf(env->link_path, sizeof env->link_path, "%s/gcc", env->dir);
    if (lw < 0 || (size_t)lw >= sizeof env->link_path) {
        (void)rmdir(env->dir);
        *error = "temporary preprocessor link path too long";
        return false;
    }
    if (symlink(target_path, env->link_path) != 0) {
        (void)rmdir(env->dir);
        *error = "cannot create preprocessor symbolic link";
        return false;
    }
    int pw = snprintf(env->path_env, sizeof env->path_env, "PATH=%s", env->dir);
    int tw = snprintf(env->tmp_env, sizeof env->tmp_env, "TMPDIR=%s", tmpdir);
    if (pw < 0 || (size_t)pw >= sizeof env->path_env || tw < 0 || (size_t)tw >= sizeof env->tmp_env) {
        (void)unlink(env->link_path);
        (void)rmdir(env->dir);
        *error = "preprocessor environment entry too long";
        return false;
    }
    env->envp[0] = env->path_env;
    env->envp[1] = env->tmp_env;
    env->envp[2] = (char *)"LC_ALL=C";
    env->envp[3] = NULL;
    env->active = true;
    return true;
}

void promise_cpp_cleanup(promise_cpp_env_t *env) {
    if (env != NULL && env->active) {
        (void)unlink(env->link_path);
        (void)rmdir(env->dir);
        env->active = false;
    }
}

bool promise_cpp_probe(const promise_cpp_env_t *env, const char **error) {
    char probe_path[PROMISE_PATH_MAX + 16];
    int nw = snprintf(probe_path, sizeof probe_path, "%s/probe.c", env->dir);
    if (nw < 0 || (size_t)nw >= sizeof probe_path) {
        *error = "preprocessor probe path too long";
        return false;
    }
    static const char probe_src[] = "#define GATE_CPP_OK 42\nint gate_cpp_probe = GATE_CPP_OK;\n";
    int fd = open(probe_path, O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (fd < 0) {
        *error = "cannot create preprocessor probe file";
        return false;
    }
    size_t off = 0U;
    size_t total = sizeof probe_src - 1U;
    while (off < total) {
        ssize_t n = write(fd, probe_src + off, total - off);
        if (n <= 0) {
            (void)close(fd);
            (void)unlink(probe_path);
            *error = "cannot write preprocessor probe file";
            return false;
        }
        off += (size_t)n;
    }
    if (close(fd) != 0) {
        (void)unlink(probe_path);
        *error = "cannot close preprocessor probe file";
        return false;
    }
    char *argv[9];
    argv[0] = (char *)env->link_path;
    argv[1] = (char *)"-E";
    argv[2] = (char *)"-D__CPROVER__";
    argv[3] = (char *)"-m64";
    argv[4] = (char *)"-std=gnu17";
    argv[5] = probe_path;
    argv[6] = (char *)"-o";
    argv[7] = (char *)"-";
    argv[8] = NULL;
    spawn_outcome_t outcome;
    bool ok = spawn_run(env->link_path, argv, env->envp, g_stdout_buf, sizeof g_stdout_buf - 1U, g_stderr_buf,
                        sizeof g_stderr_buf - 1U, &outcome);
    (void)unlink(probe_path);
    g_stdout_buf[outcome.out_len] = '\0';
    g_stderr_buf[outcome.err_len] = '\0';
    if (!ok || outcome.signaled || outcome.exit_code != 0) {
        if (outcome.exit_code == 127) {
            *error = "preprocessor --cpp could not be run";
        } else {
            (void)snprintf(g_cbmc_error, sizeof g_cbmc_error, "preprocessor --cpp failed (exit %d)",
                           outcome.exit_code);
            *error = g_cbmc_error;
        }
        return false;
    }
    if (outcome.out_len == 0U) {
        *error = "preprocessor --cpp produced no output";
        return false;
    }
    if (strstr(g_stdout_buf, "gate_cpp_probe") == NULL || strstr(g_stdout_buf, "42") == NULL ||
        strstr(g_stdout_buf, "GATE_CPP_OK") != NULL) {
        *error = "preprocessor --cpp produced unexpected output";
        return false;
    }
    return true;
}

bool promise_cbmc_check_messages(const json_doc_t *doc, const char **error) {
    const json_node_t *root = json_get(doc, doc->root);
    if (root == NULL || root->kind != JSON_ARRAY) {
        *error = "prover output root is not a JSON array";
        return false;
    }
    for (uint32_t elem = root->first_child; elem != JSON_NONE; elem = json_get(doc, elem)->next_sibling) {
        uint32_t msg_type = json_obj_find(doc, elem, "messageType");
        if (msg_type != JSON_NONE && json_str_equals(doc, msg_type, "ERROR")) {
            uint32_t txt_id = json_obj_find(doc, elem, "messageText");
            const json_node_t *txt = json_get(doc, txt_id);
            char detail[PROMISE_REASON_MAX];
            detail[0] = '\0';
            if (txt != NULL && txt->kind == JSON_STRING) {
                (void)json_copy_string(doc, txt->val_off, txt->val_len, detail, sizeof detail);
            }
            if (detail[0] != '\0') {
                (void)snprintf(g_cbmc_error, sizeof g_cbmc_error, "prover reported an error: %s", detail);
            } else {
                (void)snprintf(g_cbmc_error, sizeof g_cbmc_error, "prover reported an error");
            }
            *error = g_cbmc_error;
            return false;
        }
    }
    return true;
}

bool promise_parse_cbmc_doc(const char *text, size_t len, int exit_code, json_doc_t *doc, uint32_t *out_result_id,
                            const char **error) {
    if (!json_parse(text, len, doc)) {
        *error = "prover output is not valid JSON";
        return false;
    }
    if (!promise_cbmc_check_messages(doc, error)) {
        return false;
    }
    const json_node_t *root = json_get(doc, doc->root);
    uint32_t status_id = JSON_NONE;
    uint32_t result_id = JSON_NONE;
    for (uint32_t elem = root->first_child; elem != JSON_NONE; elem = json_get(doc, elem)->next_sibling) {
        uint32_t st = json_obj_find(doc, elem, "cProverStatus");
        if (st != JSON_NONE) {
            status_id = st;
        }
        uint32_t res = json_obj_find(doc, elem, "result");
        if (res != JSON_NONE) {
            result_id = res;
        }
    }
    if (status_id == JSON_NONE) {
        *error = "prover output missing cProverStatus";
        return false;
    }
    bool expect_ok = (exit_code == 0);
    if (expect_ok && !json_str_equals(doc, status_id, "success")) {
        *error = "prover status disagrees with exit code 0";
        return false;
    }
    if (!expect_ok && !json_str_equals(doc, status_id, "failure")) {
        *error = "prover status disagrees with exit code 10";
        return false;
    }
    *out_result_id = result_id;
    return true;
}

promise_call_status_t promise_cbmc_run_args(const char *cbmc_path, char *const argv[], char *const envp[],
                                            int *out_exit, size_t *out_len, bool allow_any_exit, const char **error,
                                            char *err_out, size_t err_cap) {
    spawn_outcome_t outcome;
    bool ok = spawn_run(cbmc_path, argv, envp, g_stdout_buf, sizeof g_stdout_buf - 1U, g_stderr_buf,
                        sizeof g_stderr_buf - 1U, &outcome);
    g_stdout_buf[outcome.out_len] = '\0';
    g_stderr_buf[outcome.err_len] = '\0';
    if (err_cap > 0U) {
        (void)snprintf(err_out, err_cap, "%s", g_stderr_buf);
    }
    if (outcome.timed_out || outcome.output_overflow) {
        *error = (outcome.error != NULL) ? outcome.error : "prover did not finish";
        return PROMISE_CALL_NOT_FINISHED;
    }
    if (!ok) {
        *error = (outcome.error != NULL) ? outcome.error : "prover did not finish";
        return PROMISE_CALL_ERROR;
    }
    if (outcome.signaled) {
        *error = "prover killed by signal";
        return (outcome.term_signal == 9 || outcome.term_signal == 24) ? PROMISE_CALL_NOT_FINISHED
                                                                       : PROMISE_CALL_ERROR;
    }
    if (!allow_any_exit && outcome.exit_code != 0 && outcome.exit_code != 10) {
        *error = "prover returned unexpected exit status";
        return PROMISE_CALL_ERROR;
    }
    *out_exit = outcome.exit_code;
    *out_len = outcome.out_len;
    return PROMISE_CALL_OK;
}

promise_call_status_t promise_cbmc_check_fn(const promise_opts_t *opts, const char *function_name, bool with_trace,
                                            int *out_exit, size_t *out_len, const char **error, char *err_out,
                                            size_t err_cap) {
    char unwind_str[32];
    (void)snprintf(unwind_str, sizeof unwind_str, "%u", opts->unwind);
    char *argv[32];
    int argc = 0;
    argv[argc++] = (char *)opts->cbmc_path;
    argv[argc++] = (char *)"--c17";
    argv[argc++] = (char *)"--arch";
    argv[argc++] = (char *)opts->arch;
    argv[argc++] = (char *)"--no-self-loops-to-assumptions";
    argv[argc++] = (char *)"--function";
    argv[argc++] = (char *)function_name;
    argv[argc++] = (char *)"--json-ui";
    if (with_trace) {
        argv[argc++] = (char *)"--trace";
    }
    argv[argc++] = (char *)"--bounds-check";
    argv[argc++] = (char *)"--pointer-check";
    argv[argc++] = (char *)"--pointer-overflow-check";
    argv[argc++] = (char *)"--signed-overflow-check";
    argv[argc++] = (char *)"--unsigned-overflow-check";
    argv[argc++] = (char *)"--conversion-check";
    argv[argc++] = (char *)"--div-by-zero-check";
    argv[argc++] = (char *)"--undefined-shift-check";
    argv[argc++] = (char *)"--memory-leak-check";
    argv[argc++] = (char *)"--unwinding-assertions";
    argv[argc++] = (char *)"--unwind";
    argv[argc++] = unwind_str;
    argv[argc++] = (char *)opts->input_path;
    argv[argc] = NULL;
    return promise_cbmc_run_args(opts->cbmc_path, argv, opts->cbmc_env, out_exit, out_len, false, error, err_out,
                                 err_cap);
}

static bool invoke_cbmc(const promise_opts_t *opts, const char *function_name, bool with_trace, int *out_exit,
                        size_t *out_len, const char **error, char *err_out, size_t err_cap) {
    return promise_cbmc_check_fn(opts, function_name, with_trace, out_exit, out_len, error, err_out, err_cap) ==
           PROMISE_CALL_OK;
}

bool promise_scan_results(const json_doc_t *doc, uint32_t result_id, bool allow_unknown, uint32_t *first_violation,
                          uint32_t *first_unwind, const char **error) {
    *first_violation = JSON_NONE;
    *first_unwind = JSON_NONE;
    const json_node_t *result = json_get(doc, result_id);
    if (result == NULL || result->kind != JSON_ARRAY) {
        *error = "prover output missing result array";
        return false;
    }
    for (uint32_t item = result->first_child; item != JSON_NONE; item = json_get(doc, item)->next_sibling) {
        uint32_t st_id = json_obj_find(doc, item, "status");
        if (st_id == JSON_NONE) {
            *error = "prover result item missing status";
            return false;
        }
        if (json_str_equals(doc, st_id, "SUCCESS")) {
            continue;
        }
        if (allow_unknown && json_str_equals(doc, st_id, "UNKNOWN")) {
            continue;
        }
        if (!json_str_equals(doc, st_id, "FAILURE")) {
            *error = "prover result item has unfinished status";
            return false;
        }
        if (promise_is_unwind_failure(doc, item)) {
            if (*first_unwind == JSON_NONE) {
                *first_unwind = item;
            }
        } else {
            if (*first_violation == JSON_NONE) {
                *first_violation = item;
            }
        }
    }
    return true;
}

void promise_copy_property(const json_doc_t *doc, uint32_t item_id, char *out, size_t cap) {
    uint32_t prop_id = json_obj_find(doc, item_id, "property");
    const json_node_t *prop = json_get(doc, prop_id);
    if (prop != NULL && prop->kind == JSON_STRING) {
        (void)json_copy_string(doc, prop->val_off, prop->val_len, out, cap);
    }
}

static bool check_meets(const promise_opts_t *opts, const char *name, promise_entry_t *entry, const char **error,
                        char *err_out, size_t err_cap) {
    char fn_name[PROMISE_PROP_MAX];
    char assert_prefix[PROMISE_PROP_MAX];
    (void)snprintf(fn_name, sizeof fn_name, "ctest_meets_%s", name);
    (void)snprintf(assert_prefix, sizeof assert_prefix, "ctest_meets_%s.assertion.", name);
    if (!promise_check_goto_assumes(opts, fn_name, 1U, error, err_out, err_cap)) {
        return false;
    }
    if (!promise_guard_check_tokens(error)) {
        return false;
    }
    int exit_code = -1;
    size_t out_len = 0U;
    if (!invoke_cbmc(opts, fn_name, true, &exit_code, &out_len, error, err_out, err_cap)) {
        return false;
    }
    json_doc_t doc;
    uint32_t result_id = JSON_NONE;
    if (!promise_parse_cbmc_doc(g_stdout_buf, out_len, exit_code, &doc, &result_id, error)) {
        return false;
    }
    uint32_t first_violation = JSON_NONE;
    uint32_t first_unwind = JSON_NONE;
    if (!promise_scan_results(&doc, result_id, exit_code == 10, &first_violation, &first_unwind, error)) {
        return false;
    }
    if (exit_code == 0) {
        if (first_violation != JSON_NONE || first_unwind != JSON_NONE) {
            *error = "meets succeeded despite a failing property";
            return false;
        }
        entry->verdict = PROMISE_VACUOUS;
        return true;
    }
    if (first_violation != JSON_NONE) {
        uint32_t prop_id = json_obj_find(&doc, first_violation, "property");
        if (json_str_starts_with(&doc, prop_id, assert_prefix)) {
            entry->verdict = PROMISE_PROVED;
            return true;
        }
        entry->verdict = PROMISE_VIOLATED;
        promise_copy_property(&doc, first_violation, entry->property, sizeof entry->property);
        promise_extract_trace_values(&doc, first_violation, entry);
        return true;
    }
    if (first_unwind != JSON_NONE) {
        entry->verdict = PROMISE_BOUNDED;
        promise_copy_property(&doc, first_unwind, entry->property, sizeof entry->property);
        return true;
    }
    *error = "meets failed without a failing property";
    return false;
}

bool promise_check_one(const promise_opts_t *opts, const char *name, promise_entry_t *entry, const char **error,
                       char *err_out, size_t err_cap) {
    memset(entry, 0, sizeof *entry);
    (void)snprintf(entry->name, sizeof entry->name, "%s", name);
    char fn_name[PROMISE_PROP_MAX];
    (void)snprintf(fn_name, sizeof fn_name, "ctest_prove_%s", name);
    if (!promise_check_goto_assumes(opts, fn_name, 1U, error, err_out, err_cap)) {
        return false;
    }
    if (!promise_guard_check_tokens(error)) {
        return false;
    }
    int exit_code = -1;
    size_t out_len = 0U;
    if (!invoke_cbmc(opts, fn_name, true, &exit_code, &out_len, error, err_out, err_cap)) {
        return false;
    }
    json_doc_t doc;
    uint32_t result_id = JSON_NONE;
    if (!promise_parse_cbmc_doc(g_stdout_buf, out_len, exit_code, &doc, &result_id, error)) {
        return false;
    }
    uint32_t first_violation = JSON_NONE;
    uint32_t first_unwind = JSON_NONE;
    if (!promise_scan_results(&doc, result_id, exit_code == 10, &first_violation, &first_unwind, error)) {
        return false;
    }
    if (exit_code == 10) {
        if (first_violation != JSON_NONE) {
            entry->verdict = PROMISE_VIOLATED;
            promise_copy_property(&doc, first_violation, entry->property, sizeof entry->property);
            promise_extract_trace_values(&doc, first_violation, entry);
            return true;
        }
        if (first_unwind != JSON_NONE) {
            entry->verdict = PROMISE_BOUNDED;
            promise_copy_property(&doc, first_unwind, entry->property, sizeof entry->property);
            return true;
        }
        *error = "prove failed without a failing property";
        return false;
    }
    if (first_violation != JSON_NONE || first_unwind != JSON_NONE) {
        *error = "prove succeeded despite a failing property";
        return false;
    }
    return check_meets(opts, name, entry, error, err_out, err_cap);
}
