#include "contract_promises.h"

#include "buffer.h"
#include "repo_path.h"
#include "text_set.h"

enum { PROMISE_LIST_LIMIT = 20 };

struct promise_scan {
    struct judge_context *context;
    struct text_set bucks;
    struct text *promises;
    size_t promise_count;
    struct text *orphan_promises;
    size_t orphan_count;
    struct text *code;
    size_t code_count;
    struct text *live_code;
    size_t live_code_count;
};

static struct text package_buck_path(struct arena *arena, struct text prefix)
{
    if (prefix.length == 0) {
        return text_of("BUCK");
    }
    struct buffer out;
    buffer_start(&out, arena);
    buffer_add_text(&out, prefix);
    buffer_add_string(&out, "/BUCK");
    return buffer_text(&out);
}

static bool find_promises_prefix(struct text path, struct text *prefix)
{
    size_t start = 0;
    for (size_t i = 0; i < path.length; i++) {
        if (path.bytes[i] != '/') {
            continue;
        }
        struct text segment = {path.bytes + start, i - start};
        if (text_is(segment, "promises")) {
            *prefix = (struct text){path.bytes, start > 0 ? start - 1 : 0};
            return true;
        }
        start = i + 1;
    }
    return false;
}

static bool is_code_file(struct text path)
{
    struct text base = text_after_last(path, '/');
    return text_is(base, "BUCK") || text_ends_with(base, text_of(".c")) ||
           text_ends_with(base, text_of(".h")) || text_ends_with(base, text_of(".inc"));
}

static bool is_regular_mode(const struct json_value *mode)
{
    return json_is_string(mode, "100644") || json_is_string(mode, "100755");
}

static struct text_set head_buck_paths(struct arena *arena, const struct gitfacts *facts)
{
    struct text *items = arena_allocate(arena, (facts->tree_count + 1) * sizeof *items);
    size_t count = 0;
    for (size_t i = 0; i < facts->tree_count; i++) {
        struct text path = facts->tree[i].path;
        if (is_regular_mode(facts->tree[i].mode) && text_is(text_after_last(path, '/'), "BUCK")) {
            items[count] = path;
            count++;
        }
    }
    struct text_set result;
    text_set_build(arena, items, count, &result);
    return result;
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
        struct text buck = package_buck_path(scan->context->arena, prefix);
        if (!text_set_has(&scan->bucks, buck)) {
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
    if (find_promises_prefix(change->path, &prefix)) {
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
            find_promises_prefix(facts->changed[i].path, &prefix)) {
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

void contract_promises_findings(struct judge_context *context, const struct gitfacts *facts)
{
    if (!has_promise_change(facts)) {
        return;
    }
    struct arena *arena = context->arena;
    size_t size = (facts->changed_count + 1) * sizeof(struct text);
    struct promise_scan scan = {context, head_buck_paths(arena, facts),
                                arena_allocate(arena, size), 0,
                                arena_allocate(arena, size), 0,
                                arena_allocate(arena, size), 0,
                                arena_allocate(arena, size), 0};
    for (size_t i = 0; i < facts->changed_count; i++) {
        record_change(&scan, &facts->changed[i]);
    }
    emit_with_code(&scan);
}
