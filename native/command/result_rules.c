#include "result_rules.h"

#include "buffer.h"
#include "directory.h"
#include "file_io.h"
#include "json_read.h"
#include "native_text.h"

struct collecting {
    struct pyaccess access;
    struct json_value *errors;
    struct json_value *notes;
};

static bool refuse(struct pyaccess access, const char *path, const char *why, struct text what)
{
    struct buffer message;
    buffer_start(&message, access.arena);
    buffer_add_string(&message, "result ");
    buffer_add_text(&message, native_text_decode(access.arena, path));
    buffer_add_string(&message, why);
    buffer_add_text(&message, what);
    return pyaccess_raise(access, "InternalError", buffer_text(&message));
}

static bool parse_result(struct pyaccess access, const char *path, struct json_value **document)
{
    struct text bytes;
    struct failure problem;
    failure_clear(&problem);
    if (!file_read(access.arena, path, &bytes, access.failure)) {
        return false;
    }
    if (json_parse(access.arena, bytes, document, &problem)) {
        return true;
    }
    return failure_is_value_error(&problem) ? refuse(access, path, " is not valid JSON: ", problem.message)
                                            : pyaccess_raise(access, problem.kind, problem.message);
}

static bool collect_finding(const struct collecting *collecting, const struct json_value *finding)
{
    const struct json_value *rule = finding->kind == JSON_OBJECT ? json_get_literal(finding, "rule") : NULL;
    const struct json_value *severity = finding->kind == JSON_OBJECT ? json_get_literal(finding, "severity") : NULL;
    if (rule == NULL || rule->kind != JSON_STRING || severity == NULL) {
        return false;
    }
    bool is_error = json_is_string(severity, "error");
    if (!is_error && !json_is_string(severity, "info")) {
        return false;
    }
    json_append(collecting->access.arena, is_error ? collecting->errors : collecting->notes, json_string(collecting->access.arena, rule->string));
    return true;
}

static bool collect_file(const struct collecting *collecting, const char *path)
{
    struct json_value *document = NULL;
    if (!parse_result(collecting->access, path, &document)) {
        return false;
    }
    const struct json_value *gate = document->kind == JSON_OBJECT ? json_get_literal(document, "gate") : NULL;
    const struct json_value *findings = document->kind == JSON_OBJECT ? json_get_literal(document, "findings") : NULL;
    if (gate == NULL || gate->kind != JSON_STRING || findings == NULL || findings->kind != JSON_ARRAY) {
        return refuse(collecting->access, path, " is not the result of a gate", text_of(""));
    }
    for (size_t i = 0; i < findings->count; i++) {
        if (!collect_finding(collecting, findings->items[i])) {
            return refuse(collecting->access, path, " has a finding without a rule or with a bad severity", text_of(""));
        }
    }
    return true;
}

static bool collect_directory(const struct collecting *collecting, const char *path)
{
    struct directory_listing listing;
    size_t results = 0;
    if (!directory_list(collecting->access.arena, path, &listing, collecting->access.failure)) {
        return false;
    }
    for (size_t i = 0; i < listing.count; i++) {
        if (!text_ends_with(listing.names[i], text_of(".json"))) {
            continue;
        }
        results++;
        if (!collect_file(collecting, directory_join(collecting->access.arena, path, listing.names[i]))) {
            return false;
        }
    }
    return results > 0 || refuse(collecting->access, path, " is a directory without a .json file", text_of(""));
}

static struct text_set set_of(struct arena *arena, const struct json_value *names)
{
    struct text_set set;
    struct text *items = arena_allocate(arena, (names->count + 1) * sizeof *items);
    for (size_t i = 0; i < names->count; i++) {
        items[i] = names->items[i]->string;
    }
    text_set_build(arena, items, names->count, &set);
    return set;
}

bool result_rules_read(struct pyaccess access, const char *path, struct result_rules *rules)
{
    const struct collecting collecting = {access, json_new(access.arena, JSON_ARRAY), json_new(access.arena, JSON_ARRAY)};
    if (!(directory_exists(path) ? collect_directory(&collecting, path) : collect_file(&collecting, path))) {
        return false;
    }
    rules->errors = set_of(access.arena, collecting.errors);
    struct text_set notes = set_of(access.arena, collecting.notes);
    rules->notes = text_set_minus(access.arena, &notes, &rules->errors);
    return true;
}
