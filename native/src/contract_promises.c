#include "contract_promises.h"

#include "promise_path.h"
#include "repo_path.h"
#include "text_set.h"

enum { PROMISE_LIST_LIMIT = 20 };

struct promise_scan {
    struct judge_context *context;
    const struct gitfacts *facts;
    struct text *promises;
    size_t promise_count;
    struct text *orphan_promises;
    size_t orphan_count;
    struct text *code;
    size_t code_count;
    struct text *live_code;
    size_t live_code_count;
};

static bool package_removed(struct arena *arena, const struct gitfacts *facts, struct text prefix)
{
    struct text *paths = arena_allocate(arena, (facts->tree_count + 1) * sizeof *paths);
    for (size_t i = 0; i < facts->tree_count; i++) {
        paths[i] = facts->tree[i].path;
    }
    return promise_package_removed(prefix, paths, facts->tree_count);
}

static bool is_code_file(struct text path)
{
    struct text base = text_after_last(path, '/');
    return text_is(base, "BUCK") || text_ends_with(base, text_of(".c")) ||
           text_ends_with(base, text_of(".h")) || text_ends_with(base, text_of(".inc"));
}

static struct json_value *capped_list_json(struct arena *arena, const struct text_set *items)
{
    size_t limit = items->count < PROMISE_LIST_LIMIT ? items->count : PROMISE_LIST_LIMIT;
    struct json_value *array = json_sized(arena, JSON_ARRAY, limit);
    for (size_t i = 0; i < limit; i++) {
        json_append(arena, array, json_string(arena, items->items[i]));
    }
    return array;
}

static void add_with_code_finding(struct judge_context *context, const struct text_set *promises, const struct text_set *code)
{
    struct json_value *finding = judge_finding(context, "promise-with-code", SEVERITY_ERROR);
    json_put_literal(context->arena, finding, "promises", capped_list_json(context->arena, promises));
    json_put_literal(context->arena, finding, "promises_total", json_integer(context->arena, (long long)promises->count));
    json_put_literal(context->arena, finding, "code", capped_list_json(context->arena, code));
    json_put_literal(context->arena, finding, "code_total", json_integer(context->arena, (long long)code->count));
}

static void record_promise_change(struct promise_scan *scan, struct text shown, struct text prefix, bool deleted)
{
    if (deleted) {
        if (package_removed(scan->context->arena, scan->facts, prefix)) {
            scan->orphan_promises[scan->orphan_count] = shown;
            scan->orphan_count++;
            return;
        }
        struct json_value *finding = judge_finding(scan->context, "promise-removed", SEVERITY_ERROR);
        json_put_literal(scan->context->arena, finding, "path", json_string(scan->context->arena, shown));
    }
    scan->promises[scan->promise_count] = shown;
    scan->promise_count++;
}

static void record_code_change(struct promise_scan *scan, struct text shown, bool deleted)
{
    scan->code[scan->code_count] = shown;
    scan->code_count++;
    if (!deleted) {
        scan->live_code[scan->live_code_count] = shown;
        scan->live_code_count++;
    }
}

static void record_change(struct promise_scan *scan, const struct git_change *change)
{
    if (repo_path_unsafe_reason(change->path) != NULL) {
        return;
    }
    bool deleted = json_is_string(change->status, "D");
    struct text shown = repo_path_display(scan->context->arena, change->path);
    struct text prefix = {NULL, 0};
    if (promise_path(change->path, &prefix)) {
        record_promise_change(scan, shown, prefix, deleted);
        return;
    }
    if (is_code_file(change->path)) {
        record_code_change(scan, shown, deleted);
    }
}

static bool has_promise_change(const struct gitfacts *facts)
{
    struct text prefix;
    for (size_t i = 0; i < facts->changed_count; i++) {
        if (repo_path_unsafe_reason(facts->changed[i].path) == NULL &&
            promise_path(facts->changed[i].path, &prefix)) {
            return true;
        }
    }
    return false;
}

static void emit_orphan_with_code(const struct promise_scan *scan)
{
    if (scan->orphan_count == 0 || scan->live_code_count == 0) {
        return;
    }
    struct arena *arena = scan->context->arena;
    struct text_set promises;
    struct text_set code;
    text_set_build(arena, scan->orphan_promises, scan->orphan_count, &promises);
    text_set_build(arena, scan->live_code, scan->live_code_count, &code);
    add_with_code_finding(scan->context, &promises, &code);
}

static void emit_with_code(const struct promise_scan *scan)
{
    if (scan->promise_count == 0) {
        emit_orphan_with_code(scan);
        return;
    }
    if (scan->code_count == 0) {
        return;
    }
    struct arena *arena = scan->context->arena;
    struct text_set promises;
    struct text_set orphans;
    struct text_set code;
    text_set_build(arena, scan->promises, scan->promise_count, &promises);
    if (scan->orphan_count > 0 && scan->live_code_count > 0) {
        text_set_build(arena, scan->orphan_promises, scan->orphan_count, &orphans);
        promises = text_set_join(arena, &promises, &orphans);
    }
    text_set_build(arena, scan->code, scan->code_count, &code);
    add_with_code_finding(scan->context, &promises, &code);
}

static bool names_promises(const struct glob *glob)
{
    for (size_t i = 0; i + 1 < glob->count; i++) {
        if (text_is(glob->segments[i], "promises")) {
            return true;
        }
    }
    return false;
}

static void collect_patterns(struct arena *arena, const struct contract_task *task, bool named,
                             struct text_set *patterns)
{
    struct text *items = arena_allocate(arena, (task->allowed.count + 1) * sizeof *items);
    size_t count = 0;
    for (size_t i = 0; i < task->allowed.count; i++) {
        const struct glob *glob = &task->allowed.globs[i];
        if (names_promises(glob) == named) {
            items[count] = glob->pattern;
            count++;
        }
    }
    text_set_build(arena, items, count, patterns);
}

static struct json_value *add_pattern_finding(struct judge_context *context, const char *rule,
                                              const struct text_set *patterns)
{
    struct json_value *finding = judge_finding(context, rule, SEVERITY_ERROR);
    json_put_literal(context->arena, finding, "patterns", capped_list_json(context->arena, patterns));
    json_put_literal(context->arena, finding, "patterns_total",
                     json_integer(context->arena, (long long)patterns->count));
    return finding;
}

static bool lists_witness_gates(const struct json_value *only)
{
    bool witness_tests = false;
    bool mutants_witness = false;
    for (size_t i = 0; only->kind == JSON_ARRAY && i < only->count; i++) {
        witness_tests = witness_tests || json_is_string(only->items[i], "witness-tests");
        mutants_witness = mutants_witness || json_is_string(only->items[i], "mutants-witness");
    }
    return witness_tests && mutants_witness;
}

static bool mutants_witness_selected(struct judge_context *context, bool *is_selected)
{
    const struct json_value *given = json_get_literal(context->manifest->inputs, "plan");
    const char *path = NULL;
    struct json_value *plan = NULL;
    *is_selected = false;
    if (given == NULL || given->kind == JSON_NULL) {
        return true;
    }
    if (!judge_path(context, "plan", &path) || !judge_read_json(context, path, &plan)) {
        return false;
    }
    const struct json_value *only = json_get_literal(plan, "only");
    *is_selected = only != NULL && (only->kind == JSON_NULL || lists_witness_gates(only));
    return true;
}

static bool promise_author_contract(struct judge_context *context, const struct contract_task *task)
{
    struct text_set patterns;
    collect_patterns(context->arena, task, false, &patterns);
    if (patterns.count > 0) {
        add_pattern_finding(context, "allowed-not-promises", &patterns);
    }
    bool is_selected = false;
    if (!mutants_witness_selected(context, &is_selected)) {
        return false;
    }
    if (!is_selected) {
        struct json_value *finding = judge_finding(context, "promise-strength-unchecked", SEVERITY_ERROR);
        json_put_text(context->arena, finding, "role", task->role);
    }
    return true;
}

static void other_role_contract(struct judge_context *context, const struct contract_task *task)
{
    struct text_set patterns;
    collect_patterns(context->arena, task, true, &patterns);
    if (patterns.count == 0) {
        return;
    }
    struct json_value *finding = add_pattern_finding(context, "allowed-promises", &patterns);
    json_put_text(context->arena, finding, "role", task->role);
}

struct role_scan {
    struct judge_context *context;
    const struct contract_task *task;
    const struct gitfacts *facts;
};

static bool removed_with_package(const struct role_scan *scan, const struct git_change *change,
                                 struct text prefix)
{
    if (!json_is_string(change->status, "D")) {
        return false;
    }
    return package_removed(scan->context->arena, scan->facts, prefix);
}

static void promise_author_path(const struct role_scan *scan, const struct git_change *change, bool is_promise)
{
    if (is_promise) {
        return;
    }
    struct json_value *finding = judge_finding(scan->context, "outside-promises", SEVERITY_ERROR);
    json_put_text(scan->context->arena, finding, "path",
                  repo_path_display(scan->context->arena, change->path));
}

static void promise_role_path(const struct role_scan *scan, const struct git_change *change,
                              struct text prefix, bool is_promise)
{
    if (!is_promise || removed_with_package(scan, change, prefix)) {
        return;
    }
    struct json_value *finding = judge_finding(scan->context, "promise-outside-role", SEVERITY_ERROR);
    json_put_text(scan->context->arena, finding, "path",
                  repo_path_display(scan->context->arena, change->path));
    json_put_text(scan->context->arena, finding, "role", scan->task->role);
}

static void role_changes(struct judge_context *context, const struct contract_task *task,
                         const struct gitfacts *facts)
{
    struct role_scan scan = {context, task, facts};
    bool author = text_is(task->role, "promise-author");
    for (size_t i = 0; i < facts->changed_count; i++) {
        const struct git_change *change = &facts->changed[i];
        struct text prefix = {NULL, 0};
        bool is_promise = promise_path(change->path, &prefix);
        if (author) {
            promise_author_path(&scan, change, is_promise);
        } else {
            promise_role_path(&scan, change, prefix, is_promise);
        }
    }
}

static bool contract_role_findings(struct judge_context *context, const struct contract_task *task,
                                   const struct gitfacts *facts)
{
    if (text_is(task->role, "promise-author")) {
        if (!promise_author_contract(context, task)) {
            return false;
        }
    } else {
        other_role_contract(context, task);
    }
    role_changes(context, task, facts);
    return true;
}

bool contract_promises_findings(struct judge_context *context, const struct contract_task *task,
                                const struct gitfacts *facts)
{
    if (!contract_role_findings(context, task, facts)) {
        return false;
    }
    if (!has_promise_change(facts)) {
        return true;
    }
    struct arena *arena = context->arena;
    size_t size = (facts->changed_count + 1) * sizeof(struct text);
    struct promise_scan scan = {context, facts,
                                arena_allocate(arena, size), 0,
                                arena_allocate(arena, size), 0,
                                arena_allocate(arena, size), 0,
                                arena_allocate(arena, size), 0};
    for (size_t i = 0; i < facts->changed_count; i++) {
        record_change(&scan, &facts->changed[i]);
    }
    emit_with_code(&scan);
    return true;
}
