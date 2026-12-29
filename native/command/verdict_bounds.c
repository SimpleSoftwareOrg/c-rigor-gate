#include "verdict_bounds.h"

enum file_state { FILE_LIST_MISSING, FILE_NOT_FOUND, FILE_REMOVED, FILE_PRESENT };
enum gate_state { GATE_MISSING, GATE_STOPPED, GATE_RAN };

static void add_problem(struct arena *arena, struct json_value *problems, const char *message)
{
    json_append(arena, problems, json_literal(arena, message));
}

static bool split_name(struct text name, struct text *path, struct text *function)
{
    const char *colon = NULL;
    for (size_t index = 0; index < name.length; index++) {
        if (name.bytes[index] == ':') {
            colon = name.bytes + index;
        }
    }
    if (colon == NULL || colon == name.bytes || colon + 1 == name.bytes + name.length) {
        return false;
    }
    *path = (struct text){name.bytes, (size_t)(colon - name.bytes)};
    *function = (struct text){colon + 1, (size_t)(name.bytes + name.length - colon - 1)};
    return true;
}

static const struct json_value *named_entry(const struct json_value *list, const char *key, const char *wanted)
{
    if (list == NULL || list->kind != JSON_ARRAY) {
        return NULL;
    }
    for (size_t index = 0; index < list->count; index++) {
        const struct json_value *entry = list->items[index];
        if (json_is_string(json_get_literal(entry, key), wanted)) {
            return entry;
        }
    }
    return NULL;
}

static enum gate_state gate_state_of(const struct json_value *core, const struct json_value **gate)
{
    const struct json_value *gates = json_get_literal(core, "gates");
    const struct json_value *checks = json_get_literal(core, "checks");
    *gate = named_entry(gates, "id", "promise-weaker");
    if (*gate == NULL) {
        return GATE_MISSING;
    }
    const struct json_value *record = named_entry(checks, "key", "promise-weaker");
    if (record == NULL || !json_is_string(json_get_literal(record, "applies"), "yes")) {
        return GATE_STOPPED;
    }
    return GATE_RAN;
}

static enum file_state promise_state(const struct json_value *core, struct text path)
{
    const struct json_value *inputs = json_get_literal(core, "inputs");
    const struct json_value *files = json_get_literal(inputs, "promise_files");
    if (files == NULL || files->kind != JSON_ARRAY) {
        return FILE_LIST_MISSING;
    }
    for (size_t index = 0; index < files->count; index++) {
        const struct json_value *entry = files->items[index];
        const struct json_value *listed = json_get_literal(entry, "path");
        if (listed == NULL || listed->kind != JSON_STRING || !text_equal(listed->string, path)) {
            continue;
        }
        const struct json_value *blob = json_get_literal(entry, "blob");
        return blob != NULL && blob->kind == JSON_STRING && blob->string.length > 0 ? FILE_PRESENT : FILE_REMOVED;
    }
    return FILE_NOT_FOUND;
}

static bool bound_entry(const struct json_value *entry)
{
    return json_is_string(json_get_literal(entry, "kind"), "proof-bound");
}

static bool valid_names(struct arena *arena, const struct json_value *assumptions, struct json_value *problems, size_t *count)
{
    *count = 0;
    for (size_t index = 0; index < assumptions->count; index++) {
        const struct json_value *entry = assumptions->items[index];
        if (!bound_entry(entry)) {
            continue;
        }
        (*count)++;
        const struct json_value *name = json_get_literal(entry, "name");
        struct text path;
        struct text function;
        if (name == NULL || name->kind != JSON_STRING || !split_name(name->string, &path, &function)) {
            add_problem(arena, problems, "core.assumptions has a malformed proof-bound name");
            return false;
        }
    }
    return true;
}

static bool within_findings(const struct json_value *gate, size_t count)
{
    const struct json_value *findings = json_get_literal(gate, "findings_count");
    return json_is_integer(findings) && findings->integer >= 0 && findings->integer >= (long long)count;
}

static const char *state_message(enum file_state state)
{
    if (state == FILE_LIST_MISSING) {
        return "core.assumptions lists a proof-bound without promise_files";
    }
    if (state == FILE_NOT_FOUND) {
        return "core.assumptions lists a proof-bound for a path that is not a promise file";
    }
    if (state == FILE_REMOVED) {
        return "core.assumptions lists a proof-bound for a file removed at the head";
    }
    return NULL;
}

static bool check_paths(struct arena *arena, const struct json_value *core, const struct json_value *assumptions,
                        struct json_value *problems)
{
    bool good = true;
    for (size_t index = 0; index < assumptions->count; index++) {
        const struct json_value *entry = assumptions->items[index];
        const struct json_value *name = json_get_literal(entry, "name");
        struct text path;
        struct text function;
        if (!bound_entry(entry) || name == NULL || !split_name(name->string, &path, &function)) {
            continue;
        }
        const char *message = state_message(promise_state(core, path));
        if (message != NULL) {
            add_problem(arena, problems, message);
            good = false;
        }
    }
    return good;
}

void verdict_bounds_recheck(struct arena *arena, const struct json_value *core, const struct json_value *assumptions,
                            struct json_value *problems)
{
    size_t count = 0;
    if (!valid_names(arena, assumptions, problems, &count) || count == 0) {
        return;
    }
    const struct json_value *gate = NULL;
    enum gate_state state = gate_state_of(core, &gate);
    if (state != GATE_RAN) {
        add_problem(arena, problems, state == GATE_MISSING ? "core.assumptions lists a proof-bound for an unknown gate"
                                                           : "core.assumptions lists a proof-bound for a gate that did not run");
        return;
    }
    if (!within_findings(gate, count)) {
        add_problem(arena, problems, "core.assumptions proof-bound entries exceed gate findings_count");
        return;
    }
    (void)check_paths(arena, core, assumptions, problems);
}
