#include "promise_weaker.h"

#include "buffer.h"
#include "repo_path.h"

static bool is_lower_hex(char character)
{
    return (character >= '0' && character <= '9') || (character >= 'a' && character <= 'f');
}

bool promise_is_sha256(const struct json_value *value)
{
    if (value == NULL || value->kind != JSON_STRING || value->string.length != SHA256_HEX_LENGTH) {
        return false;
    }
    for (size_t i = 0; i < SHA256_HEX_LENGTH; i++) {
        if (!is_lower_hex(value->string.bytes[i])) {
            return false;
        }
    }
    return true;
}

bool promise_is_non_negative(const struct json_value *value)
{
    return value != NULL && value->kind == JSON_INTEGER && value->digits.length == 0 && value->integer >= 0;
}

bool promise_is_non_empty_string(const struct json_value *value)
{
    return value != NULL && value->kind == JSON_STRING && value->string.length > 0;
}

struct json_value *promise_base_finding(struct judge_context *context, const char *rule, enum severity severity,
                                        const struct promise_file *file)
{
    struct json_value *finding = judge_finding(context, rule, severity);
    json_put_literal(context->arena, finding, "path", json_string(context->arena, file->shown));
    json_put_literal(context->arena, finding, "target", json_string(context->arena, file->target));
    return finding;
}

static void add_scope_bounds(struct buffer *scope, const struct promise_file *file)
{
    if (file->old_proved) {
        buffer_add_signed(scope, file->old_unwind);
    } else {
        buffer_add_string(scope, "none");
    }
    buffer_add_byte(scope, ':');
    buffer_add_text(scope, file->new_text_sha256);
    buffer_add_byte(scope, ':');
    if (file->new_proved) {
        buffer_add_signed(scope, file->new_unwind);
    } else {
        buffer_add_string(scope, "none");
    }
}

static void promise_add_scope(struct buffer *scope, const struct promise_file *file, struct text name)
{
    buffer_add_text(scope, file->path);
    buffer_add_byte(scope, ':');
    buffer_add_text(scope, name);
    buffer_add_byte(scope, ':');
    buffer_add_text(scope, file->old_text_sha256);
    buffer_add_byte(scope, ':');
    add_scope_bounds(scope, file);
}

struct text promise_approval_scope(struct arena *arena, const struct promise_file *file, struct text name)
{
    struct buffer scope;
    buffer_start(&scope, arena);
    promise_add_scope(&scope, file, name);
    return buffer_text(&scope);
}

void promise_put_scope(struct judge_context *context, struct json_value *finding, const struct promise_file *file,
                       struct text name)
{
    struct text scope = promise_approval_scope(context->arena, file, name);
    json_put_literal(context->arena, finding, "scope", json_string(context->arena, scope));
}

static void record_used_approval(struct judge_context *context, struct promise_approval_state *state,
                                 const struct approval *approval)
{
    if (state->used.count == state->capacity) {
        struct approval_stems grown;
        state->capacity = state->capacity == 0 ? 16 : state->capacity * 2;
        approvals_stems_start(context->arena, &grown, state->capacity);
        for (size_t i = 0; i < state->used.count; i++) {
            grown.items[i] = state->used.items[i];
        }
        grown.count = state->used.count;
        state->used = grown;
    }
    (void)approvals_use(context, &state->used, approval);
}

enum severity promise_severity_scope(struct judge_context *context, const struct promise_file *file, struct text scope)
{
    if (file->approvals == NULL || file->approvals->set == NULL) {
        return SEVERITY_ERROR;
    }
    const struct approval *approval = approvals_covering(file->approvals->set, "promise-weaker", scope);
    if (approval == NULL) {
        return SEVERITY_ERROR;
    }
    record_used_approval(context, file->approvals, approval);
    return SEVERITY_INFO;
}

enum severity promise_severity_for(struct judge_context *context, const struct promise_file *file, struct text name)
{
    struct text scope = promise_approval_scope(context->arena, file, name);
    return promise_severity_scope(context, file, scope);
}

void promise_not_compared(struct judge_context *context, const struct promise_file *file, const char *reason,
                          struct text function)
{
    struct json_value *finding = promise_base_finding(context, "promise-not-compared", SEVERITY_ERROR, file);
    json_put_literal(context->arena, finding, "reason", json_literal(context->arena, reason));
    if (function.length > 0) {
        json_put_literal(context->arena, finding, "function", json_string(context->arena, function));
    }
}

void promise_emit_function_info(struct judge_context *context, const struct promise_file *file, const char *rule,
                                struct text name)
{
    struct json_value *finding = promise_base_finding(context, rule, SEVERITY_INFO, file);
    json_put_literal(context->arena, finding, "function", json_string(context->arena, name));
}

void promise_emit_word_info(struct judge_context *context, const struct promise_file *file, const char *word,
                            struct text name)
{
    const char *rule = text_is(text_of(word), "proved") ? "promise-proved" : "promise-tested";
    struct json_value *finding = promise_base_finding(context, rule, SEVERITY_INFO, file);
    json_put_literal(context->arena, finding, "function", json_string(context->arena, name));
    json_put_literal(context->arena, finding, "word", json_literal(context->arena, word));
    if (text_is(text_of(word), "proved")) {
        json_put_literal(context->arena, finding, "unwind", json_integer(context->arena, file->new_unwind));
    }
}

void promise_emit_undecided(struct judge_context *context, const struct promise_file *file, struct text name,
                            const struct json_value *entry)
{
    enum severity severity = promise_severity_for(context, file, name);
    struct json_value *finding = promise_base_finding(context, "promise-undecided", severity, file);
    const struct json_value *reason = json_get_literal(entry, "reason");
    struct json_value *property = json_get_literal(entry, "property");
    json_put_literal(context->arena, finding, "function", json_string(context->arena, name));
    promise_put_scope(context, finding, file, name);
    if (reason != NULL && reason->kind == JSON_STRING && reason->string.length > 0) {
        json_put_literal(context->arena, finding, "reason", json_string(context->arena, reason->string));
    } else {
        json_put_literal(context->arena, finding, "reason", json_literal(context->arena, "unknown"));
    }
    if (property != NULL) {
        json_put_literal(context->arena, finding, "property", property);
    }
}

long long promise_effective_unwind(bool proved, long long unwind)
{
    return proved ? unwind : PROMISE_COMPARE_UNWIND;
}

bool promise_bound_smaller(const struct promise_file *file)
{
    return file->old_proved && file->new_proved && file->new_unwind < file->old_unwind;
}

bool promise_needs_compare(const struct promise_file *file)
{
    return !text_equal(file->old_text_sha256, file->new_text_sha256) || promise_bound_smaller(file);
}
