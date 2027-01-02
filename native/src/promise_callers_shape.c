#include "promise_callers_judge.h"

#include "pycheck.h"

#include <string.h>

static const char *const result_keys[] = {"callers", "counts", "schema", "sources", "unwind"};
static const char *const counts_keys[] = {"callers", "calls", "shown", "not-shown", "undecided", "undecided-reasons"};
static const char *const caller_keys[] = {"caller", "calls", "file", "line", "fault"};
static const char *const call_keys[] = {"callee", "file", "line", "word", "reason", "input", "under"};
static const char *const source_keys[] = {"path", "preprocessed_sha256"};
static const char *const fault_keys[] = {"file", "line"};

static bool natural_value(const struct json_value *value)
{
    return value != NULL && json_is_natural(value) && value->digits.length == 0U;
}

static bool ident_first(char letter)
{
    return (letter >= 'a' && letter <= 'z') || (letter >= 'A' && letter <= 'Z') || letter == '_';
}

static bool ident_rest(char letter)
{
    return ident_first(letter) || (letter >= '0' && letter <= '9');
}

static bool valid_identifier(struct text value)
{
    if (value.length == 0U || !ident_first(value.bytes[0])) {
        return false;
    }
    for (size_t index = 1U; index < value.length; index++) {
        if (!ident_rest(value.bytes[index])) {
            return false;
        }
    }
    return true;
}

static bool hex_letter(char letter)
{
    return (letter >= '0' && letter <= '9') || (letter >= 'a' && letter <= 'f');
}

static bool valid_sha256(struct text value)
{
    if (value.length != 64U) {
        return false;
    }
    for (size_t index = 0U; index < value.length; index++) {
        if (!hex_letter(value.bytes[index])) {
            return false;
        }
    }
    return true;
}

bool promise_callers_count_reason(struct promise_callers_counts *counts, struct text reason)
{
    if (reason.length == 0U || reason.length >= PROMISE_CALLERS_REASON_MAX) {
        return false;
    }
    for (size_t index = 0U; index < counts->reason_count; index++) {
        if (strlen(counts->reasons[index].reason) == reason.length &&
            memcmp(counts->reasons[index].reason, reason.bytes, reason.length) == 0) {
            counts->reasons[index].count++;
            return true;
        }
    }
    if (counts->reason_count >= PROMISE_CALLERS_MAX_REASONS) {
        return false;
    }
    struct promise_callers_reason_count *item = &counts->reasons[counts->reason_count++];
    memcpy(item->reason, reason.bytes, reason.length);
    item->reason[reason.length] = '\0';
    item->count = 1U;
    return true;
}

static bool result_name_in_plan(const struct promise_callers_module *module, struct text name)
{
    return text_set_has(&module->files, name);
}

static const char *source_result(const struct promise_callers_module *module,
                                 const struct json_value *path)
{
    if (!result_name_in_plan(module, path->string)) {
        return "unknown-file";
    }
    return NULL;
}

static const char *check_source_item(const struct promise_callers_module *module, const struct json_value *item)
{
    struct name_list keys = {source_keys, sizeof source_keys / sizeof source_keys[0]};
    if (item == NULL || item->kind != JSON_OBJECT || !pycheck_exact_keys(item, keys)) {
        return "damaged-result";
    }
    const struct json_value *path = json_get_literal(item, "path");
    const struct json_value *sha = json_get_literal(item, "preprocessed_sha256");
    if (path == NULL || path->kind != JSON_STRING || path->string.length == 0U ||
        sha == NULL || sha->kind != JSON_STRING || !valid_sha256(sha->string)) {
        return "damaged-result";
    }
    return source_result(module, path);
}

static bool same_field(const struct json_value *left, const struct json_value *right, const char *name)
{
    return text_equal(json_get_literal(left, name)->string, json_get_literal(right, name)->string);
}

static bool same_sources(const struct json_value *left, const struct json_value *right)
{
    bool same = left->count == right->count;
    for (size_t index = 0U; same && index < left->count; index++) {
        same = same_field(left->items[index], right->items[index], "path") &&
               same_field(left->items[index], right->items[index], "preprocessed_sha256");
    }
    return same;
}

static const char *check_sources(const struct promise_callers_module *module, const struct json_value *value)
{
    if (value == NULL || value->kind != JSON_ARRAY) {
        return "damaged-result";
    }
    for (size_t index = 0U; index < value->count; index++) {
        const char *problem = check_source_item(module, value->items[index]);
        if (problem != NULL) {
            return problem;
        }
    }
    return same_sources(value, module->sources) ? NULL : "other-sources";
}

static const char *check_header(const struct promise_callers_module *module, const struct json_value *document)
{
    struct name_list keys = {result_keys, sizeof result_keys / sizeof result_keys[0]};
    if (document->kind != JSON_OBJECT || !pycheck_exact_keys(document, keys)) {
        return "damaged-result";
    }
    const struct json_value *schema = json_get_literal(document, "schema");
    if (schema == NULL || !json_is_string(schema, "promise-module-callers/2")) {
        return "wrong-schema";
    }
    const struct json_value *unwind = json_get_literal(document, "unwind");
    if (!natural_value(unwind) || unwind->integer <= 0) {
        return "damaged-result";
    }
    return check_sources(module, json_get_literal(document, "sources"));
}

static const char *check_shown(const struct json_value *call)
{
    return json_get_literal(call, "reason") == NULL && json_get_literal(call, "input") == NULL ? NULL
                                                                                             : "damaged-result";
}

static const char *check_not_shown(const struct json_value *call)
{
    const struct json_value *input = json_get_literal(call, "input");
    if (json_get_literal(call, "reason") != NULL || input == NULL || input->kind != JSON_OBJECT) {
        return "damaged-result";
    }
    return NULL;
}

static const char *check_undecided(const struct json_value *call)
{
    const struct json_value *reason = json_get_literal(call, "reason");
    if (json_get_literal(call, "input") != NULL || reason == NULL || reason->kind != JSON_STRING ||
        reason->string.length == 0U || reason->string.length >= PROMISE_CALLERS_REASON_MAX) {
        return "damaged-result";
    }
    return NULL;
}

static const char *check_word_extra(const struct json_value *call, struct text word)
{
    if (text_is(word, "shown")) {
        return check_shown(call);
    }
    if (text_is(word, "not-shown")) {
        return check_not_shown(call);
    }
    return check_undecided(call);
}

static const char *check_call_word(const struct json_value *call)
{
    const struct json_value *word = json_get_literal(call, "word");
    if (word == NULL || word->kind != JSON_STRING) {
        return "damaged-result";
    }
    if (!json_is_string(word, "shown") && !json_is_string(word, "not-shown") &&
        !json_is_string(word, "undecided")) {
        return "damaged-result";
    }
    return check_word_extra(call, word->string);
}

static const char *check_call_place(const struct promise_callers_module *module, const struct json_value *call)
{
    const struct json_value *callee = json_get_literal(call, "callee");
    const struct json_value *file = json_get_literal(call, "file");
    const struct json_value *line = json_get_literal(call, "line");
    if (callee == NULL || callee->kind != JSON_STRING || !valid_identifier(callee->string) ||
        file == NULL || file->kind != JSON_STRING || !natural_value(line)) {
        return "damaged-result";
    }
    if (!text_set_has(&module->promises, callee->string)) {
        return "unknown-promise";
    }
    return result_name_in_plan(module, file->string) ? NULL : "unknown-file";
}

static const char *check_call(const struct promise_callers_module *module, const struct json_value *call)
{
    struct name_list keys = {call_keys, sizeof call_keys / sizeof call_keys[0]};
    if (call == NULL || call->kind != JSON_OBJECT || !pycheck_only_keys(call, keys)) {
        return "damaged-result";
    }
    const char *problem = check_call_place(module, call);
    return problem != NULL ? problem : check_call_word(call);
}

static bool count_call(const struct json_value *call, struct promise_callers_counts *counts)
{
    const struct json_value *word = json_get_literal(call, "word");
    counts->calls++;
    if (json_is_string(word, "shown")) {
        counts->shown++;
        counts->under_own += json_get_literal(call, "under") == NULL ? 0 : 1;
        return true;
    }
    if (json_is_string(word, "not-shown")) {
        counts->not_shown++;
        return true;
    }
    counts->undecided++;
    return promise_callers_count_reason(counts, json_get_literal(call, "reason")->string);
}

static const char *check_fault(const struct promise_callers_module *module, const struct json_value *entry)
{
    const struct json_value *fault = json_get_literal(entry, "fault");
    if (fault == NULL) {
        return NULL;
    }
    struct name_list keys = {fault_keys, sizeof fault_keys / sizeof fault_keys[0]};
    const struct json_value *file = fault->kind == JSON_OBJECT ? json_get_literal(fault, "file") : NULL;
    const struct json_value *line = fault->kind == JSON_OBJECT ? json_get_literal(fault, "line") : NULL;
    if (fault->kind != JSON_OBJECT || !pycheck_exact_keys(fault, keys) || file == NULL ||
        file->kind != JSON_STRING || !natural_value(line)) {
        return "damaged-result";
    }
    return result_name_in_plan(module, file->string) ? NULL : "unknown-file";
}

static const char *check_caller_name(const struct json_value *caller)
{
    if (caller == NULL) {
        return "damaged-result";
    }
    if (caller->kind == JSON_NULL) {
        return NULL;
    }
    if (caller->kind != JSON_STRING || !valid_identifier(caller->string)) {
        return "damaged-result";
    }
    return NULL;
}

static const char *check_caller_head(const struct promise_callers_module *module, const struct json_value *entry)
{
    const struct json_value *caller = json_get_literal(entry, "caller");
    const struct json_value *file = json_get_literal(entry, "file");
    const struct json_value *line = json_get_literal(entry, "line");
    const struct json_value *calls = json_get_literal(entry, "calls");
    if (check_caller_name(caller) != NULL || calls == NULL || calls->kind != JSON_ARRAY || !natural_value(line) ||
        file == NULL || file->kind != JSON_STRING) {
        return "damaged-result";
    }
    if (!result_name_in_plan(module, file->string)) {
        return "unknown-file";
    }
    return check_fault(module, entry);
}

static const char *check_condition(const struct promise_callers_module *module, const struct json_value *caller,
                                   const struct json_value *call)
{
    const struct json_value *under = json_get_literal(call, "under");
    if (under == NULL) {
        return NULL;
    }
    if (under->kind != JSON_STRING || !json_is_string(json_get_literal(call, "word"), "shown") ||
        caller->kind != JSON_STRING || !text_equal(under->string, caller->string)) {
        return "damaged-result";
    }
    return text_set_has(&module->promises, under->string) ? NULL : "unknown-promise";
}

static const char *check_caller_calls(const struct promise_callers_module *module, const struct json_value *entry,
                                      struct promise_callers_counts *counts)
{
    const struct json_value *calls = json_get_literal(entry, "calls");
    for (size_t index = 0U; index < calls->count; index++) {
        const char *problem = check_call(module, calls->items[index]);
        if (problem == NULL) {
            problem = check_condition(module, json_get_literal(entry, "caller"), calls->items[index]);
        }
        if (problem != NULL) {
            return problem;
        }
        if (!count_call(calls->items[index], counts)) {
            return "damaged-result";
        }
    }
    return NULL;
}

static const char *check_caller_entry(const struct promise_callers_module *module, const struct json_value *entry,
                                      struct promise_callers_counts *counts)
{
    struct name_list keys = {caller_keys, sizeof caller_keys / sizeof caller_keys[0]};
    if (entry == NULL || entry->kind != JSON_OBJECT || !pycheck_only_keys(entry, keys)) {
        return "damaged-result";
    }
    const char *problem = check_caller_head(module, entry);
    if (problem != NULL) {
        return problem;
    }
    problem = check_caller_calls(module, entry, counts);
    if (problem == NULL) {
        counts->callers++;
    }
    return problem;
}

static const char *check_callers(const struct promise_callers_module *module, const struct json_value *document,
                                 struct promise_callers_counts *counts)
{
    const struct json_value *callers = json_get_literal(document, "callers");
    if (callers == NULL || callers->kind != JSON_ARRAY) {
        return "damaged-result";
    }
    for (size_t index = 0U; index < callers->count; index++) {
        const char *problem = check_caller_entry(module, callers->items[index], counts);
        if (problem != NULL) {
            return problem;
        }
    }
    return NULL;
}

static const char *check_reason_map(const struct promise_callers_counts *counts, const struct json_value *reasons)
{
    if (reasons == NULL || reasons->kind != JSON_OBJECT || reasons->count != counts->reason_count) {
        return "counts-mismatch";
    }
    for (size_t index = 0U; index < counts->reason_count; index++) {
        const struct json_value *value = json_get(reasons, text_of(counts->reasons[index].reason));
        if (value == NULL || !natural_value(value) || (size_t)value->integer != counts->reasons[index].count) {
            return "counts-mismatch";
        }
    }
    return NULL;
}

static const char *check_counts_shape(const struct json_value *value)
{
    struct name_list keys = {counts_keys, sizeof counts_keys / sizeof counts_keys[0]};
    if (value == NULL || value->kind != JSON_OBJECT || !pycheck_exact_keys(value, keys)) {
        return "damaged-result";
    }
    const char *numbers[] = {"callers", "calls", "shown", "not-shown", "undecided"};
    for (size_t index = 0U; index < sizeof numbers / sizeof numbers[0]; index++) {
        if (!natural_value(json_get_literal(value, numbers[index]))) {
            return "damaged-result";
        }
    }
    const struct json_value *reasons = json_get_literal(value, "undecided-reasons");
    if (reasons == NULL || reasons->kind != JSON_OBJECT) {
        return "damaged-result";
    }
    for (size_t index = 0U; index < reasons->count; index++) {
        if (!natural_value(reasons->members[index].value)) {
            return "damaged-result";
        }
    }
    return NULL;
}

static const char *check_counts_values(const struct promise_callers_counts *counts, const struct json_value *value)
{
    if (!json_number_equals(json_get_literal(value, "callers"), counts->callers) ||
        !json_number_equals(json_get_literal(value, "calls"), counts->calls) ||
        !json_number_equals(json_get_literal(value, "shown"), counts->shown) ||
        !json_number_equals(json_get_literal(value, "not-shown"), counts->not_shown) ||
        !json_number_equals(json_get_literal(value, "undecided"), counts->undecided)) {
        return "counts-mismatch";
    }
    return check_reason_map(counts, json_get_literal(value, "undecided-reasons"));
}

static const char *check_counts(const struct promise_callers_counts *counts, const struct json_value *document)
{
    const struct json_value *value = json_get_literal(document, "counts");
    const char *problem = check_counts_shape(value);
    return problem != NULL ? problem : check_counts_values(counts, value);
}

const char *promise_callers_check_shape(const struct promise_callers_module *module,
                                         const struct json_value *document, struct promise_callers_counts *counts)
{
    const char *problem = check_header(module, document);
    if (problem != NULL) {
        return problem;
    }
    problem = check_callers(module, document, counts);
    return problem != NULL ? problem : check_counts(counts, document);
}

static bool count_calls(const struct json_value *calls, struct promise_callers_counts *counts)
{
    for (size_t index = 0U; index < calls->count; index++) {
        if (!count_call(calls->items[index], counts)) {
            return false;
        }
    }
    return true;
}

bool promise_callers_count_entries(const struct json_value *document, struct promise_callers_counts *counts)
{
    const struct json_value *callers = json_get_literal(document, "callers");
    for (size_t index = 0U; index < callers->count; index++) {
        counts->callers++;
        if (!count_calls(json_get_literal(callers->items[index], "calls"), counts)) {
            return false;
        }
    }
    return true;
}
