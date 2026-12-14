#include "collect_part.h"

#include "tool_error.h"

static bool is_number(const struct json_value *value)
{
    return value != NULL && value->kind == JSON_INTEGER && value->digits.length == 0;
}

bool collect_part_valid(const struct json_value *part)
{
    const struct json_value *position = json_get_literal(part, "index");
    const struct json_value *count = json_get_literal(part, "count");
    if (!is_number(position) || !is_number(count) || position->integer < 1 || position->integer > count->integer) {
        return false;
    }
    return json_is_string_list(json_get_literal(part, "to_run")) && json_is_string_list(json_get_literal(part, "ran"));
}

struct json_value *collect_part_ids(struct arena *arena, const struct json_value *list)
{
    struct json_value *ids = json_new(arena, JSON_OBJECT);
    for (size_t i = 0; i < list->count; i++) {
        json_set(arena, ids, list->items[i]->string, json_boolean(arena, true));
    }
    return ids;
}

bool collect_part_ran(const struct json_value *ran, const struct json_value *mutant)
{
    const struct json_value *identity = json_get_literal(mutant, "id");
    return identity != NULL && identity->kind == JSON_STRING && json_get(ran, identity->string) != NULL;
}

static struct json_value *part_record(struct arena *arena, const struct json_value *part)
{
    static const char *const keys[] = {"index", "count", "to_run", "ran"};
    struct json_value *record = json_new(arena, JSON_OBJECT);
    for (size_t i = 0; i < sizeof keys / sizeof keys[0]; i++) {
        json_put_literal(arena, record, keys[i], json_get_literal(part, keys[i]));
    }
    return record;
}

bool collect_part(struct work work, const struct json_value *manifest, struct json_value *report)
{
    const struct json_value *part = json_get_literal(manifest, "part");
    if (part == NULL) {
        return true;
    }
    if (!collect_part_valid(part)) {
        return tool_exit_literal(work, "tool.py: the part of the manifest is not K of N, 1 <= K <= N, with the ids to_run and ran");
    }
    const struct json_value *ran = collect_part_ids(work.arena, json_get_literal(part, "ran"));
    const struct json_value *mutants = json_get_literal(report, "mutants");
    for (size_t i = 0; i < mutants->count; i++) {
        if (!collect_part_ran(ran, mutants->items[i])) {
            json_set_literal(work.arena, mutants->items[i], "runs", json_new(work.arena, JSON_OBJECT));
        }
    }
    json_put_literal(work.arena, report, "part", part_record(work.arena, part));
    return true;
}
