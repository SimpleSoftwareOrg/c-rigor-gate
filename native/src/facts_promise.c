#include "facts.h"

#include "pycheck.h"
#include "repo_path.h"

#include <string.h>

static const char *const promise_keys[] = {"functions", "module", "proved", "sources", "unwind"};

static bool ident_first(char value)
{
    return value == '_' || (value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z');
}

static bool ident_rest(char value)
{
    return ident_first(value) || (value >= '0' && value <= '9');
}

static bool valid_identifier(struct text value)
{
    if (value.length == 0 || !ident_first(value.bytes[0])) {
        return false;
    }
    for (size_t i = 1; i < value.length; i++) {
        if (!ident_rest(value.bytes[i])) {
            return false;
        }
    }
    return true;
}

static bool promise_functions(const struct facts_reader *reader, const struct json_value *value, struct text_set *set)
{
    if (value->kind != JSON_ARRAY) {
        return facts_fail(reader, "promise functions must be a list");
    }
    struct text *items = arena_allocate(reader->arena, (value->count + 1) * sizeof *items);
    for (size_t i = 0; i < value->count; i++) {
        if (value->items[i]->kind != JSON_STRING || !valid_identifier(value->items[i]->string)) {
            return facts_fail(reader, "promise functions must be C identifiers");
        }
        items[i] = value->items[i]->string;
    }
    return text_set_build(reader->arena, items, value->count, set) || facts_fail(reader, "duplicate promise function");
}

static bool promise_sources(const struct facts_reader *reader, const struct json_value *value, struct text_set *set)
{
    if (value->kind != JSON_ARRAY) {
        return facts_fail(reader, "promise sources must be a list");
    }
    struct text *items = arena_allocate(reader->arena, (value->count + 1) * sizeof *items);
    for (size_t i = 0; i < value->count; i++) {
        if (value->items[i]->kind != JSON_STRING || repo_path_unsafe_reason(value->items[i]->string) != NULL) {
            return facts_fail(reader, "promise sources must be relative paths");
        }
        items[i] = value->items[i]->string;
    }
    return text_set_build(reader->arena, items, value->count, set) || facts_fail(reader, "duplicate promise source");
}

static bool promise_module_value(const struct facts_reader *reader, const struct json_value *value, struct text *module)
{
    if (value->kind != JSON_STRING || value->string.length == 0 || !regex_fullmatch(&reader->patterns.label, value->string)) {
        return facts_fail(reader, "promise module must be a label");
    }
    *module = value->string;
    return true;
}

static bool promise_proved_value(const struct facts_reader *reader, const struct json_value *value, bool *proved)
{
    if (value->kind != JSON_TRUE && value->kind != JSON_FALSE) {
        return facts_fail(reader, "promise proved must be a boolean");
    }
    *proved = value->kind == JSON_TRUE;
    return true;
}

static bool promise_unwind_value(const struct facts_reader *reader, const struct json_value *value, bool proved,
                                 struct facts_promise *promise)
{
    bool is_null = value->kind == JSON_NULL;
    bool is_positive = value->kind == JSON_INTEGER && value->digits.length == 0 && value->integer >= 1;
    if (!is_null && !is_positive) {
        return facts_fail(reader, "promise unwind must be a positive integer or null");
    }
    if (proved != is_positive) {
        return facts_fail(reader, "promise proved and unwind disagree");
    }
    promise->has_unwind = is_positive;
    promise->unwind = is_positive ? value->integer : 0;
    return true;
}

bool facts_parse_promise(const struct facts_reader *reader, const struct json_value *document, struct facts *facts)
{
    const struct json_value *promise = json_get_literal(document, "promise");
    if (promise->kind != JSON_OBJECT || !pycheck_exact_keys(promise, (struct name_list){promise_keys, 5})) {
        return facts_fail(reader, "promise facts must be an object with functions, module, proved, sources, unwind");
    }
    struct facts_promise *out = &facts->promise;
    return promise_functions(reader, json_get_literal(promise, "functions"), &out->functions) &&
           promise_sources(reader, json_get_literal(promise, "sources"), &out->sources) &&
           promise_module_value(reader, json_get_literal(promise, "module"), &out->module) &&
           promise_proved_value(reader, json_get_literal(promise, "proved"), &out->proved) &&
           promise_unwind_value(reader, json_get_literal(promise, "unwind"), out->proved, out);
}
