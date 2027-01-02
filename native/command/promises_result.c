#include "promises_result.h"

#include "buffer.h"
#include "file_io.h"
#include "json.h"
#include "json_read.h"
#include "pyrepr.h"

#include <string.h>

enum result_rule {
    RULE_KEPT,
    RULE_NEW,
    RULE_WEAKENED,
    RULE_UNDECIDED,
    RULE_NOT_COMPARED,
    RULE_PROVED,
    RULE_TESTED,
    RULE_NOT_PROVED,
    RULE_DROPPED,
    RULE_REFUSED,
    RULE_UNKNOWN
};

struct result_state {
    bool kept;
    bool weakened;
    bool undecided;
    bool not_compared;
    bool proved;
    bool tested;
    bool not_proved;
    bool dropped;
    enum promise_approval approval;
    struct text reason;
    struct text not_proved_reason;
};

struct result_scan {
    struct arena *arena;
    struct failure *failure;
    struct promise_report *report;
    struct result_state *states;
};

static const char *const rule_names[] = {"promise-kept",       "promise-new",        "promise-weakened", "promise-undecided",
                                         "promise-not-compared", "promise-proved",     "promise-tested",   "promise-not-proved",
                                         "promise-dropped",    "promise-refused"};

static bool refuse(struct arena *arena, struct failure *failure, const char *what, struct text detail)
{
    struct buffer message;
    buffer_start(&message, arena);
    buffer_add_string(&message, "promises: refused result: ");
    buffer_add_string(&message, what);
    if (detail.length > 0) {
        buffer_add_string(&message, " ");
        pyrepr_text(&message, detail);
    }
    return failure_raise(failure, "InternalError", buffer_text(&message));
}

static enum result_rule rule_of(const struct json_value *rule)
{
    if (rule == NULL || rule->kind != JSON_STRING) {
        return RULE_UNKNOWN;
    }
    for (size_t index = 0; index < sizeof rule_names / sizeof rule_names[0]; index++) {
        if (text_is(rule->string, rule_names[index])) {
            return (enum result_rule)index;
        }
    }
    return RULE_UNKNOWN;
}

static bool read_reason(const struct result_scan *scan, const struct json_value *finding, struct text *reason,
                        const char *what)
{
    const struct json_value *value = json_get_literal(finding, "reason");
    if (value == NULL || value->kind != JSON_STRING || value->string.length == 0) {
        return refuse(scan->arena, scan->failure, what, text_of(""));
    }
    *reason = value->string;
    return true;
}

static bool read_severity(const struct result_scan *scan, const struct json_value *finding, enum promise_approval *approval)
{
    const struct json_value *value = json_get_literal(finding, "severity");
    if (value == NULL || value->kind != JSON_STRING) {
        return refuse(scan->arena, scan->failure, "a finding has no severity", text_of(""));
    }
    if (text_is(value->string, "error")) {
        *approval = PROMISE_APPROVAL_NOT_APPROVED;
        return true;
    }
    if (text_is(value->string, "info")) {
        *approval = PROMISE_APPROVAL_APPROVED;
        return true;
    }
    return refuse(scan->arena, scan->failure, "a finding has a bad severity", text_of(""));
}

static bool finding_path(const struct result_scan *scan, const struct json_value *finding, struct text *path)
{
    const struct json_value *value = json_get_literal(finding, "path");
    if (value == NULL || value->kind != JSON_STRING || value->string.length == 0) {
        return refuse(scan->arena, scan->failure, "a finding has no path", text_of(""));
    }
    *path = value->string;
    return true;
}

struct finding_parts {
    enum result_rule rule;
    struct text path;
    struct text function;
    struct text reason;
    enum promise_approval approval;
    bool has_function;
};

static bool parse_function(const struct result_scan *scan, const struct json_value *finding, struct finding_parts *parts)
{
    const struct json_value *function = json_get_literal(finding, "function");
    parts->has_function = function != NULL;
    if (function == NULL) {
        return true;
    }
    if (function->kind != JSON_STRING || function->string.length == 0) {
        return refuse(scan->arena, scan->failure, "a finding has a bad function", text_of(""));
    }
    parts->function = function->string;
    return true;
}

static bool rule_needs_approval(enum result_rule rule)
{
    return rule == RULE_WEAKENED || rule == RULE_UNDECIDED || rule == RULE_DROPPED;
}

static bool parse_rule_data(struct result_scan *scan, const struct json_value *finding, struct finding_parts *parts)
{
    if (parts->rule == RULE_NOT_COMPARED) {
        return read_reason(scan, finding, &parts->reason, "promise-not-compared has no reason");
    }
    if (parts->rule == RULE_NOT_PROVED) {
        return read_reason(scan, finding, &parts->reason, "promise-not-proved has no reason");
    }
    if (parts->rule == RULE_REFUSED) {
        return read_reason(scan, finding, &parts->reason, "promise-refused has no reason");
    }
    if (rule_needs_approval(parts->rule)) {
        return read_severity(scan, finding, &parts->approval);
    }
    return true;
}

static bool parse_finding(struct result_scan *scan, const struct json_value *finding, struct finding_parts *parts)
{
    if (finding->kind != JSON_OBJECT) {
        return refuse(scan->arena, scan->failure, "a finding is not an object", text_of(""));
    }
    parts->rule = rule_of(json_get_literal(finding, "rule"));
    if (parts->rule == RULE_UNKNOWN) {
        return refuse(scan->arena, scan->failure, "unknown rule", text_of(""));
    }
    parts->approval = PROMISE_APPROVAL_NONE;
    if (!finding_path(scan, finding, &parts->path) || !parse_function(scan, finding, parts) ||
        !parse_rule_data(scan, finding, parts)) {
        return false;
    }
    if (parts->rule != RULE_NOT_COMPARED && parts->rule != RULE_REFUSED && !parts->has_function) {
        return refuse(scan->arena, scan->failure, "a finding has no function", text_of(""));
    }
    return true;
}

static bool finding_matches(const struct promise_entry *entry, const struct finding_parts *parts)
{
    return text_equal(entry->shown, parts->path) &&
           (!parts->has_function || text_equal(entry->name, parts->function));
}

static void record_approval(struct result_state *state, enum promise_approval approval)
{
    if (approval > state->approval) {
        state->approval = approval;
    }
}

static void record_approved_state(struct result_state *state, const struct finding_parts *parts)
{
    if (parts->rule == RULE_WEAKENED) {
        state->weakened = true;
        record_approval(state, parts->approval);
    } else if (parts->rule == RULE_UNDECIDED) {
        state->undecided = true;
        record_approval(state, parts->approval);
    } else if (parts->rule == RULE_DROPPED) {
        state->dropped = true;
        record_approval(state, parts->approval);
    }
}

static void record_plain_state(struct result_state *state, const struct finding_parts *parts)
{
    if (parts->rule == RULE_NOT_COMPARED && !state->not_compared) {
        state->not_compared = true;
        state->reason = parts->reason;
    } else if ((parts->rule == RULE_NOT_PROVED || parts->rule == RULE_REFUSED) && !state->not_proved) {
        state->not_proved = true;
        state->not_proved_reason = parts->reason;
    } else if (parts->rule == RULE_KEPT) {
        state->kept = true;
    } else if (parts->rule == RULE_PROVED) {
        state->proved = true;
    } else if (parts->rule == RULE_TESTED) {
        state->tested = true;
    }
}

static void record_state(struct result_state *state, const struct finding_parts *parts)
{
    record_plain_state(state, parts);
    record_approved_state(state, parts);
}

static bool mapped_entry(enum promise_change kind, enum result_rule rule)
{
    if (kind == PROMISE_CHANGED || kind == PROMISE_HELPER_CHANGED) {
        return rule != RULE_DROPPED;
    }
    return kind == PROMISE_REMOVED && rule == RULE_DROPPED;
}

static bool apply_to_report(struct result_scan *scan, const struct finding_parts *parts)
{
    bool matched = false;
    for (size_t index = 0; index < scan->report->count; index++) {
        const struct promise_entry *entry = &scan->report->items[index];
        if (!finding_matches(entry, parts)) {
            continue;
        }
        matched = true;
        if (mapped_entry(entry->kind, parts->rule)) {
            record_state(&scan->states[index], parts);
        }
    }
    return matched || refuse(scan->arena, scan->failure, "the result names another promise", parts->path);
}

static bool scanning_findings(struct result_scan *scan, const struct json_value *findings)
{
    for (size_t index = 0; index < findings->count; index++) {
        struct finding_parts parts;
        if (!parse_finding(scan, findings->items[index], &parts) || !apply_to_report(scan, &parts)) {
            return false;
        }
    }
    return true;
}

static const char *state_word(const struct result_state *state)
{
    if (state->weakened) {
        return "weaker";
    }
    if (state->undecided) {
        return "undecided";
    }
    if (state->not_compared) {
        return "changed";
    }
    return state->kept ? "kept" : NULL;
}

static bool set_changed_word(struct arena *arena, struct failure *failure, struct promise_entry *entry,
                             const struct result_state *state)
{
    if (state->not_compared) {
        entry->reason = state->reason;
    }
    const char *word = state_word(state);
    bool neutral = state->proved || state->tested || state->not_proved;
    if (word == NULL && !neutral) {
        return refuse(arena, failure, "the result has no finding for", entry->name);
    }
    if (word != NULL) {
        entry->word = word;
    }
    entry->approval = state->approval;
    entry->not_proved = state->not_proved;
    entry->not_proved_reason = state->not_proved_reason;
    return true;
}

static bool apply_states(struct result_scan *scan)
{
    for (size_t index = 0; index < scan->report->count; index++) {
        struct promise_entry *entry = &scan->report->items[index];
        if (entry->kind == PROMISE_CHANGED || entry->kind == PROMISE_HELPER_CHANGED) {
            if (!set_changed_word(scan->arena, scan->failure, entry, &scan->states[index])) {
                return false;
            }
        } else if (entry->kind == PROMISE_REMOVED && scan->states[index].dropped) {
            entry->word = "removed";
            entry->approval = scan->states[index].approval;
        }
    }
    return true;
}

static bool side_matches(const struct json_value *entry, const char *key, struct text expected, bool has_side)
{
    const struct json_value *value = json_get_literal(entry, key);
    if (!has_side) {
        return value == NULL || value->kind == JSON_NULL;
    }
    return value != NULL && value->kind == JSON_STRING && text_equal(value->string, expected);
}

static bool binding_entry_matches(const struct promise_binding_file *expected, const struct json_value *entry)
{
    if (entry == NULL || entry->kind != JSON_OBJECT) {
        return false;
    }
    const struct json_value *path = json_get_literal(entry, "path");
    if (path == NULL || path->kind != JSON_STRING || !text_equal(path->string, expected->path)) {
        return false;
    }
    return side_matches(entry, "old_sha256", expected->old_sha256, expected->has_old) &&
           side_matches(entry, "new_sha256", expected->new_sha256, expected->has_new);
}

static bool binding_found(const struct promise_binding_file *expected, const struct json_value *files)
{
    for (size_t index = 0; index < files->count; index++) {
        if (binding_entry_matches(expected, files->items[index])) {
            return true;
        }
    }
    return false;
}

static bool bindings_match(const struct result_scan *scan, const struct json_value *files)
{
    if (files->count != scan->report->binding_count) {
        return false;
    }
    for (size_t index = 0; index < scan->report->binding_count; index++) {
        if (!binding_found(&scan->report->bindings[index], files)) {
            return false;
        }
    }
    return true;
}

static bool check_binding(struct result_scan *scan, const struct json_value *document)
{
    const struct json_value *metadata = document->kind == JSON_OBJECT ? json_get_literal(document, "metadata") : NULL;
    const struct json_value *files = metadata != NULL && metadata->kind == JSON_OBJECT ? json_get_literal(metadata, "files") : NULL;
    if (files == NULL || files->kind == JSON_NULL) {
        scan->report->result_binding = PROMISE_BINDING_UNBOUND;
        return true;
    }
    if (files->kind != JSON_ARRAY) {
        return refuse(scan->arena, scan->failure, "metadata.files is not an array", text_of(""));
    }
    if (!bindings_match(scan, files)) {
        return refuse(scan->arena, scan->failure, "the result is bound to other commits", text_of(""));
    }
    scan->report->result_binding = PROMISE_BINDING_BOUND;
    return true;
}

static bool validate_document(struct result_scan *scan, const struct json_value *document)
{
    const struct json_value *gate = document->kind == JSON_OBJECT ? json_get_literal(document, "gate") : NULL;
    const struct json_value *findings = document->kind == JSON_OBJECT ? json_get_literal(document, "findings") : NULL;
    if (gate == NULL || gate->kind != JSON_STRING || !text_is(gate->string, "promise-weaker") ||
        findings == NULL || findings->kind != JSON_ARRAY) {
        return refuse(scan->arena, scan->failure, "not a promise-weaker result", text_of(""));
    }
    scan->states = arena_allocate(scan->arena, (scan->report->count + 1) * sizeof *scan->states);
    memset(scan->states, 0, (scan->report->count + 1) * sizeof *scan->states);
    return scanning_findings(scan, findings) && check_binding(scan, document);
}

bool promises_result_apply(struct arena *arena, struct failure *failure, const char *path, struct promise_report *report)
{
    struct text bytes;
    struct json_value *document = NULL;
    if (!file_read(arena, path, &bytes, failure) || !json_parse(arena, bytes, &document, failure)) {
        return false;
    }
    struct result_scan scan = {arena, failure, report, NULL};
    return validate_document(&scan, document) && apply_states(&scan);
}
