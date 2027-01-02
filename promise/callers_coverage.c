#include "callers.h"

#include "json.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *g_cover_argv[512];
static char g_cover_error[PROMISE_REASON_MAX];
static char g_cover_unwind[32];
static char g_cover_status[32];
static char g_cover_file[PROMISE_PATH_MAX];
static char g_cover_lines[1U << 16];

static bool cover_fail(const char *message, const char **error)
{
    (void)snprintf(g_cover_error, sizeof g_cover_error, "%s", message);
    *error = g_cover_error;
    return false;
}

static uint32_t cover_top_field(const json_doc_t *doc, const char *key)
{
    const json_node_t *root = json_get(doc, doc->root);
    if (root == NULL || root->kind != JSON_ARRAY) {
        return JSON_NONE;
    }
    for (uint32_t item = root->first_child; item != JSON_NONE; item = json_get(doc, item)->next_sibling) {
        uint32_t found = json_obj_find(doc, item, key);
        if (found != JSON_NONE) {
            return found;
        }
    }
    return JSON_NONE;
}

static bool cover_copy_string(const json_doc_t *doc, uint32_t object, const char *key, char *out, size_t cap)
{
    uint32_t id = json_obj_find(doc, object, key);
    const json_node_t *node = json_get(doc, id);
    if (node == NULL || node->kind != JSON_STRING || (size_t)node->val_len >= cap) {
        return false;
    }
    (void)json_copy_string(doc, node->val_off, node->val_len, out, cap);
    return true;
}

static bool line_list_contains(const char *lines, uint32_t number)
{
    const char *cursor = lines;
    while (*cursor != '\0') {
        while (*cursor != '\0' && (*cursor < '0' || *cursor > '9')) {
            cursor++;
        }
        if (*cursor == '\0') {
            break;
        }
        char *end = NULL;
        unsigned long first = strtoul(cursor, &end, 10);
        cursor = end;
        if (first == (unsigned long)number) {
            return true;
        }
        if (*cursor == '-') {
            cursor++;
            unsigned long last = strtoul(cursor, &end, 10);
            if (last >= first && (unsigned long)number >= first && (unsigned long)number <= last) {
                return true;
            }
            cursor = end;
        }
    }
    return false;
}

static void mark_goal_lines(const char *file, const char *lines, bool satisfied)
{
    callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < context->caller.call_count; index++) {
        callers_call_t *call = &context->caller.calls[index];
        if (strcmp(call->file, file) != 0 || !line_list_contains(lines, call->line)) {
            continue;
        }
        call->coverage_seen = true;
        if (!satisfied) {
            call->coverage_failed = true;
            call->coverage_hits = 0U;
        } else if (!call->coverage_failed) {
            call->coverage_hits = 1U;
        }
    }
}

static bool cover_goal(const json_doc_t *doc, uint32_t goal, const char **error)
{
    if (!cover_copy_string(doc, goal, "status", g_cover_status, sizeof g_cover_status)) {
        return cover_fail("prover coverage goal has no status", error);
    }
    if (strcmp(g_cover_status, "satisfied") != 0 && strcmp(g_cover_status, "failed") != 0) {
        return cover_fail("prover coverage goal has unknown status", error);
    }
    bool satisfied = strcmp(g_cover_status, "satisfied") == 0;
    uint32_t lines_id = json_obj_find(doc, goal, "basicBlockLines");
    const json_node_t *files = json_get(doc, lines_id);
    if (files == NULL || files->kind != JSON_OBJECT) {
        return true;
    }
    for (uint32_t file_node = files->first_child; file_node != JSON_NONE;
         file_node = json_get(doc, file_node)->next_sibling) {
        const json_node_t *file_item = json_get(doc, file_node);
        if (file_item->key_len >= sizeof g_cover_file) {
            return cover_fail("prover coverage file name is too long", error);
        }
        (void)json_copy_string(doc, file_item->key_off, file_item->key_len, g_cover_file, sizeof g_cover_file);
        for (uint32_t function_node = file_item->first_child; function_node != JSON_NONE;
             function_node = json_get(doc, function_node)->next_sibling) {
            const json_node_t *line_item = json_get(doc, function_node);
            if (!json_key_equals(doc, function_node, callers_context()->caller.program_name)) {
                continue;
            }
            if (line_item == NULL || line_item->kind != JSON_STRING ||
                (size_t)line_item->val_len >= sizeof g_cover_lines) {
                return cover_fail("prover coverage goal has no readable lines", error);
            }
            (void)json_copy_string(doc, line_item->val_off, line_item->val_len, g_cover_lines,
                                   sizeof g_cover_lines);
            mark_goal_lines(g_cover_file, g_cover_lines, satisfied);
        }
    }
    return true;
}

static bool cover_parse_goals(size_t out_len, const char **error)
{
    json_doc_t doc;
    if (!json_parse(promise_stdout_buf(), out_len, &doc)) {
        (void)cover_fail(json_last_error(), error);
        return false;
    }
    if (!promise_cbmc_check_messages(&doc, error)) {
        json_free(&doc);
        return false;
    }
    uint32_t goals_id = cover_top_field(&doc, "goals");
    const json_node_t *goals = json_get(&doc, goals_id);
    if (goals == NULL || goals->kind != JSON_ARRAY) {
        json_free(&doc);
        return cover_fail("prover output missing coverage goals", error);
    }
    for (uint32_t goal = goals->first_child; goal != JSON_NONE; goal = json_get(&doc, goal)->next_sibling) {
        if (!cover_goal(&doc, goal, error)) {
            json_free(&doc);
            return false;
        }
    }
    json_free(&doc);
    return true;
}

bool callers_cover_reachability(const promise_opts_t *opts, const char **error)
{
    int argc = callers_common_proof_args(g_cover_argv, opts);
    g_cover_argv[argc++] = (char *)"--cover";
    g_cover_argv[argc++] = (char *)"location";
    g_cover_argv[argc++] = (char *)"--no-assertions";
    g_cover_argv[argc++] = (char *)"--unwind";
    (void)snprintf(g_cover_unwind, sizeof g_cover_unwind, "%u", opts->unwind);
    g_cover_argv[argc++] = g_cover_unwind;
    argc = callers_inputs_append(g_cover_argv, argc);
    g_cover_argv[argc] = NULL;
    int exit_code = -1;
    size_t out_len = 0U;
    promise_call_status_t status = callers_cbmc_call(opts, g_cover_argv, true, &exit_code, &out_len, error);
    if (status != PROMISE_CALL_OK) {
        return false;
    }
    if (exit_code != 0) {
        return cover_fail("prover coverage query did not finish", error);
    }
    return cover_parse_goals(out_len, error);
}
