#include "promise_weaker.h"

#include "json_read.h"

#include <string.h>

struct compare_state {
    const struct promise_file *file;
    struct text *names;
    size_t seen_count;
    int worst;
};

static int verdict_rank(struct text verdict)
{
    static const char *const order[] = {"kept", "new", "undecided", "removed", "weakened"};
    for (size_t i = 0; i < sizeof order / sizeof order[0]; i++) {
        if (text_is(verdict, order[i])) {
            return (int)i;
        }
    }
    return -1;
}

static bool text_contains(struct text haystack, const char *needle)
{
    size_t needle_length = strlen(needle);
    if (needle_length > haystack.length) {
        return false;
    }
    for (size_t i = 0; i <= haystack.length - needle_length; i++) {
        if (memcmp(haystack.bytes + i, needle, needle_length) == 0) {
            return true;
        }
    }
    return false;
}

static const char *failed_half(const struct json_value *failed)
{
    static const char *const words[][2] = {{"A", "requires"}, {"B", "ensures"}, {"run", "run"}, {"draw", "draw"}};
    for (size_t index = 0; failed != NULL && index < sizeof words / sizeof words[0]; index++) {
        if (json_is_string(failed, words[index][0])) {
            return words[index][1];
        }
    }
    return NULL;
}

static const char *weakened_half(const struct json_value *entry, const struct promise_file *file)
{
    const char *half = failed_half(json_get_literal(entry, "failed"));
    const struct json_value *reason = json_get_literal(entry, "reason");
    if (half != NULL) {
        return half;
    }
    if (promise_bound_smaller(file)) {
        return "unwind";
    }
    if (reason != NULL && reason->kind == JSON_STRING && text_contains(reason->string, "unwind")) {
        return "unwind";
    }
    return NULL;
}

static void copy_optional(struct arena *arena, struct json_value *finding, const struct json_value *entry,
                          const char *key)
{
    struct json_value *value = json_get_literal(entry, key);
    if (value != NULL) {
        json_put_literal(arena, finding, key, value);
    }
}

static void put_bounds(struct judge_context *context, struct json_value *finding, const struct promise_file *file)
{
    long long old_bound = promise_effective_unwind(file->old_proved, file->old_unwind);
    long long new_bound = promise_effective_unwind(file->new_proved, file->new_unwind);
    json_put_literal(context->arena, finding, "old_unwind", json_integer(context->arena, old_bound));
    json_put_literal(context->arena, finding, "new_unwind", json_integer(context->arena, new_bound));
}

void promise_emit_weakened(struct judge_context *context, const struct promise_file *file, struct text name,
                           const struct json_value *entry)
{
    struct json_value *finding = promise_base_finding(context, "promise-weakened", promise_severity_for(context, file, name), file);
    const char *half = weakened_half(entry, file);
    json_put_literal(context->arena, finding, "function", json_string(context->arena, name));
    promise_put_scope(context, finding, file, name);
    if (half != NULL) {
        json_put_literal(context->arena, finding, "half", json_literal(context->arena, half));
    }
    put_bounds(context, finding, file);
    copy_optional(context->arena, finding, entry, "given");
    copy_optional(context->arena, finding, entry, "got");
    copy_optional(context->arena, finding, entry, "property");
    copy_optional(context->arena, finding, entry, "reason");
}

static void emit_smaller_bound(struct judge_context *context, const struct promise_file *file, struct text name)
{
    struct json_value *finding = promise_base_finding(context, "promise-weakened", promise_severity_for(context, file, name), file);
    json_put_literal(context->arena, finding, "function", json_string(context->arena, name));
    promise_put_scope(context, finding, file, name);
    json_put_literal(context->arena, finding, "half", json_literal(context->arena, "unwind"));
    put_bounds(context, finding, file);
    json_put_literal(context->arena, finding, "reason", json_literal(context->arena, "new unwind bound is smaller than old unwind bound"));
}

static void emit_kept(struct judge_context *context, const struct promise_file *file, struct text name)
{
    if (promise_bound_smaller(file)) {
        emit_smaller_bound(context, file, name);
        return;
    }
    if (file->new_lists_ok && !text_set_has(&file->new_promises, name)) {
        promise_not_compared(context, file, "missing-promise", name);
        return;
    }
    if (file->old_lists_ok && !text_set_has(&file->old_promises, name)) {
        promise_emit_function_info(context, file, "promise-new", name);
        return;
    }
    promise_emit_function_info(context, file, "promise-kept", name);
}

static bool already_seen(const struct compare_state *state, struct text name)
{
    for (size_t i = 0; i < state->seen_count; i++) {
        if (text_equal(state->names[i], name)) {
            return true;
        }
    }
    return false;
}

static void dispatch_verdict(struct judge_context *context, struct compare_state *state, struct text name,
                             const struct json_value *entry)
{
    struct text verdict = json_get_literal(entry, "verdict")->string;
    int rank = verdict_rank(verdict);
    if (rank < 0) {
        promise_not_compared(context, state->file, "unknown-verdict", name);
        return;
    }
    state->worst = rank > state->worst ? rank : state->worst;
    if (text_is(verdict, "removed")) {
        return;
    }
    if (text_is(verdict, "new")) {
        promise_emit_function_info(context, state->file, "promise-new", name);
    } else if (text_is(verdict, "kept")) {
        emit_kept(context, state->file, name);
    } else if (text_is(verdict, "weakened")) {
        promise_emit_weakened(context, state->file, name, entry);
    } else {
        promise_emit_undecided(context, state->file, name, entry);
    }
}

static bool stronger_kind_ok(const struct json_value *value)
{
    return value->kind == JSON_TRUE || value->kind == JSON_FALSE || value->kind == JSON_NULL;
}

static bool stronger_ok(const struct json_value *item, const struct json_value *verdict)
{
    const struct json_value *stronger = json_get_literal(item, "stronger");
    if (stronger == NULL) {
        return !json_is_string(verdict, "kept");
    }
    return stronger_kind_ok(stronger);
}

static void judge_entry(struct judge_context *context, struct compare_state *state, const struct json_value *item)
{
    if (item->kind != JSON_OBJECT) {
        promise_not_compared(context, state->file, "damaged-result", text_of(""));
        return;
    }
    const struct json_value *name = json_get_literal(item, "name");
    const struct json_value *verdict = json_get_literal(item, "verdict");
    if (!promise_is_non_empty_string(name) || !promise_is_non_empty_string(verdict) || !stronger_ok(item, verdict)) {
        promise_not_compared(context, state->file, "damaged-result", text_of(""));
        return;
    }
    if (already_seen(state, name->string)) {
        promise_not_compared(context, state->file, "duplicate-promise", name->string);
        return;
    }
    state->names[state->seen_count++] = name->string;
    dispatch_verdict(context, state, name->string, item);
}

static bool check_result_paths(struct judge_context *context, const struct promise_file *file,
                               const struct json_value *result)
{
    const struct json_value *old_path = json_get_literal(result, "old_path");
    const struct json_value *new_path = json_get_literal(result, "new_path");
    struct text expected_old = file->has_old_path ? file->old_path : file->path;
    if (!promise_is_non_empty_string(old_path) || !promise_is_non_empty_string(new_path) ||
        !text_equal(old_path->string, expected_old) || !text_equal(new_path->string, file->path)) {
        promise_not_compared(context, file, "other-file", text_of(""));
        return false;
    }
    return true;
}

static bool check_result_hashes(struct judge_context *context, const struct promise_file *file,
                                const struct json_value *result)
{
    const struct json_value *old_sha = json_get_literal(result, "old_sha256");
    const struct json_value *new_sha = json_get_literal(result, "new_sha256");
    if (!promise_is_sha256(old_sha) || !promise_is_sha256(new_sha) ||
        !text_equal(old_sha->string, file->old_text_sha256) ||
        !text_equal(new_sha->string, file->new_text_sha256)) {
        promise_not_compared(context, file, "sha256-mismatch", text_of(""));
        return false;
    }
    return true;
}

static bool check_result_binding(struct judge_context *context, const struct promise_file *file,
                                 const struct json_value *result)
{
    return check_result_paths(context, file, result) && check_result_hashes(context, file, result);
}

static bool parse_bytes_document(struct arena *arena, const struct json_value *result,
                                 struct json_value **document)
{
    const struct json_value *bytes = json_get_literal(result, "bytes");
    if (!promise_is_non_empty_string(bytes)) {
        return false;
    }
    struct failure local_failure;
    failure_clear(&local_failure);
    return json_parse(arena, bytes->string, document, &local_failure) && (*document)->kind == JSON_OBJECT;
}

static bool parse_compare_bytes(struct judge_context *context, const struct promise_file *file,
                                const struct json_value *result, struct json_value **document)
{
    if (!parse_bytes_document(context->arena, result, document)) {
        promise_not_compared(context, file, "damaged-result", text_of(""));
        return false;
    }
    return true;
}

static bool item_weakened(const struct json_value *item)
{
    if (item->kind != JSON_OBJECT) {
        return false;
    }
    const struct json_value *verdict = json_get_literal(item, "verdict");
    return verdict != NULL && json_is_string(verdict, "weakened");
}

static bool list_has_weakened(const struct json_value *promises)
{
    if (promises == NULL || promises->kind != JSON_ARRAY) {
        return false;
    }
    for (size_t i = 0; i < promises->count; i++) {
        if (item_weakened(promises->items[i])) {
            return true;
        }
    }
    return false;
}

static bool document_has_weakened(const struct json_value *document)
{
    const struct json_value *verdict = json_get_literal(document, "verdict");
    if (verdict != NULL && json_is_string(verdict, "weakened")) {
        return true;
    }
    return list_has_weakened(json_get_literal(document, "promises"));
}

void promise_judge_same_text_result(struct judge_context *context, const struct promise_file *file,
                                    const struct json_value *result)
{
    struct json_value *document = NULL;
    if (!check_result_binding(context, file, result) || !parse_bytes_document(context->arena, result, &document)) {
        return;
    }
    if (document_has_weakened(document)) {
        promise_not_compared(context, file, "contradiction", text_of(""));
    }
}

static bool check_compare_bounds(struct judge_context *context, const struct promise_file *file,
                                 const struct json_value *bounds)
{
    if (bounds == NULL || bounds->kind != JSON_OBJECT) {
        promise_not_compared(context, file, "unwind-mismatch", text_of(""));
        return false;
    }
    const struct json_value *old_unwind = json_get_literal(bounds, "old_unwind");
    const struct json_value *new_unwind = json_get_literal(bounds, "new_unwind");
    long long old_bound = promise_effective_unwind(file->old_proved, file->old_unwind);
    long long new_bound = promise_effective_unwind(file->new_proved, file->new_unwind);
    if (!promise_is_non_negative(old_unwind) || !promise_is_non_negative(new_unwind) ||
        old_unwind->integer != old_bound || new_unwind->integer != new_bound) {
        promise_not_compared(context, file, "unwind-mismatch", text_of(""));
        return false;
    }
    return true;
}

static bool check_compare_header(struct judge_context *context, const struct promise_file *file,
                                 const struct json_value *document)
{
    const struct json_value *schema = json_get_literal(document, "schema");
    if (schema == NULL || !json_is_string(schema, "promise-compare/1")) {
        promise_not_compared(context, file, "wrong-schema", text_of(""));
        return false;
    }
    if (!check_compare_bounds(context, file, json_get_literal(document, "bounds"))) {
        return false;
    }
    const struct json_value *promises = json_get_literal(document, "promises");
    const struct json_value *verdict = json_get_literal(document, "verdict");
    if (promises == NULL || promises->kind != JSON_ARRAY || !promise_is_non_empty_string(verdict) ||
        verdict_rank(verdict->string) < 0) {
        promise_not_compared(context, file, "damaged-result", text_of(""));
        return false;
    }
    return true;
}

static void check_missing_from(struct judge_context *context, const struct promise_file *file,
                               const struct text_set *expected, const struct text_set *seen)
{
    for (size_t i = 0; i < expected->count; i++) {
        if (!text_set_has(seen, expected->items[i])) {
            promise_not_compared(context, file, "missing-promise", expected->items[i]);
        }
    }
}

static void check_missing_promises(struct judge_context *context, const struct compare_state *state)
{
    if (!state->file->old_lists_ok || !state->file->new_lists_ok) {
        return;
    }
    if (state->seen_count == 0 && state->file->old_promises.count == 0 && state->file->new_promises.count == 0) {
        promise_not_compared(context, state->file, "missing-promise-list", text_of(""));
        return;
    }
    struct text_set seen;
    text_set_build(context->arena, state->names, state->seen_count, &seen);
    check_missing_from(context, state->file, &state->file->old_promises, &seen);
    struct text_set only_new = text_set_minus(context->arena, &state->file->new_promises, &state->file->old_promises);
    check_missing_from(context, state->file, &only_new, &seen);
}

void promise_judge_changed_result(struct judge_context *context, const struct promise_file *file,
                                  const struct json_value *result)
{
    struct json_value *document = NULL;
    if (!check_result_binding(context, file, result) || !parse_compare_bytes(context, file, result, &document) ||
        !check_compare_header(context, file, document)) {
        return;
    }
    const struct json_value *promises = json_get_literal(document, "promises");
    struct compare_state state = {file, arena_allocate(context->arena, (promises->count + 1) * sizeof *state.names), 0, -1};
    for (size_t i = 0; i < promises->count; i++) {
        judge_entry(context, &state, promises->items[i]);
    }
    int overall = verdict_rank(json_get_literal(document, "verdict")->string);
    if (state.worst >= 0 && overall != state.worst) {
        promise_not_compared(context, file, "verdict-mismatch", text_of(""));
    }
    check_missing_promises(context, &state);
}
