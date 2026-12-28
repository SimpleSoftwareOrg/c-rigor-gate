#include "arguments.h"
#include "file_io.h"
#include "json_write.h"
#include "promise_discover.h"
#include "text_set.h"
#include "tool.h"

#include <string.h>

enum promise_scan_option { SOURCE, SOURCE_PATH, MODULE, PROVED, UNWIND, OUTPUT, OPTION_COUNT };

static const struct option option_table[OPTION_COUNT] = {
    [SOURCE] = {"--src", 1, false, {NULL, 0, 0}},
    [SOURCE_PATH] = {"--path", 1, false, {NULL, 0, 0}},
    [MODULE] = {"--module", 1, true, {NULL, 0, 0}},
    [PROVED] = {"--proved", 1, true, {NULL, 0, 0}},
    [UNWIND] = {"--unwind", 1, true, {NULL, 0, 0}},
    [OUTPUT] = {"--out", 1, true, {NULL, 0, 0}},
};

struct scan_state {
    struct work work;
    struct option *options;
    struct list names;
    bool proved;
    long long unwind;
};

static bool fail_reader(struct work work, const char *error)
{
    struct buffer message;
    buffer_start(&message, work.arena);
    buffer_add_string(&message, "promise_scan: ");
    buffer_add_text(&message, text_of(error == NULL ? "invalid promise text" : error));
    return work_fail(work, "SystemExit", &message);
}

static bool append_names(struct scan_state *state, struct text bytes)
{
    char (*names)[PROMISE_DISCOVER_NAME_MAX] = arena_allocate(state->work.arena,
                                                             PROMISE_DISCOVER_MAX_PROMISES * sizeof *names);
    uint32_t count = 0;
    const char *error = NULL;
    struct promise_discovery reader = {bytes.bytes, bytes.length, false, names, &count, &error};
    if (!promise_discover_names(&reader)) {
        return fail_reader(state->work, error);
    }
    for (uint32_t index = 0; index < count; index++) {
        list_add_text(state->work.arena, &state->names, text_of(names[index]));
    }
    return true;
}

static bool scan_source(struct scan_state *state, const char *path)
{
    struct text bytes;
    if (!file_read(state->work.arena, path, &bytes, state->work.failure)) {
        return false;
    }
    return append_names(state, bytes);
}

static bool parse_bool(struct work work, const char *value, bool *out)
{
    if (strcmp(value, "true") == 0) {
        *out = true;
        return true;
    }
    if (strcmp(value, "false") == 0) {
        *out = false;
        return true;
    }
    return work_fail_literal(work, "UsageError", "promise_scan: --proved must be true or false");
}

static bool parse_unwind(struct work work, const char *value, bool proved, long long *out)
{
    long long number = 0;
    bool digits = value[0] != '\0';
    for (size_t index = 0; value[index] != '\0'; index++) {
        if (value[index] < '0' || value[index] > '9') {
            digits = false;
            break;
        }
        number = number * 10 + (long long)(value[index] - '0');
    }
    if (!digits || (proved && number < 1) || (!proved && number != 0)) {
        return work_fail_literal(work, "UsageError", "promise_scan: bad --unwind");
    }
    *out = number;
    return true;
}

static bool read_values(struct scan_state *state)
{
    struct work work = state->work;
    const struct option *options = state->options;
    if (options[SOURCE].values.count != options[SOURCE_PATH].values.count) {
        return work_fail_literal(work, "UsageError", "promise_scan: --src and --path need one path each");
    }
    if (option_string(&options[MODULE])[0] == '\0') {
        return work_fail_literal(work, "UsageError", "promise_scan: empty --module");
    }
    return parse_bool(work, option_string(&options[PROVED]), &state->proved) &&
           parse_unwind(work, option_string(&options[UNWIND]), state->proved, &state->unwind);
}

static struct json_value *scan_document(struct scan_state *state)
{
    struct arena *arena = state->work.arena;
    struct text_set functions;
    (void)text_set_build(arena, state->names.items, state->names.count, &functions);
    struct text_set sources;
    struct list *paths = &state->options[SOURCE_PATH].values;
    (void)text_set_build(arena, paths->items, paths->count, &sources);
    struct json_value *document = json_new(arena, JSON_OBJECT);
    json_put_literal(arena, document, "functions", text_set_json(arena, &functions));
    json_put_literal(arena, document, "module", json_string(arena, text_of(option_string(&state->options[MODULE]))));
    json_put_literal(arena, document, "proved", json_boolean(arena, state->proved));
    json_put_literal(arena, document, "sources", text_set_json(arena, &sources));
    json_put_literal(arena, document, "unwind", state->proved ? json_integer(arena, state->unwind) : json_new(arena, JSON_NULL));
    return document;
}

enum tool_exit promise_scan_main(struct work work, int argument_count, char **arguments)
{
    struct option *options = arena_allocate(work.arena, sizeof option_table);
    memcpy(options, option_table, sizeof option_table);
    struct argument_parser parser = {"promise_scan", options, OPTION_COUNT, NULL, {NULL, 0, 0}, NULL};
    if (!arguments_parse(work, &parser, argument_count, arguments)) {
        return tool_report(work.failure);
    }
    struct scan_state state = {.work = work, .options = options};
    bool done = read_values(&state);
    for (size_t index = 0; done && index < options[SOURCE].values.count; index++) {
        done = scan_source(&state, list_text(&options[SOURCE].values, index).bytes);
    }
    if (done && state.names.count == 0) {
        done = fail_reader(work, "no promises found in input");
    }
    if (done) {
        done = tool_write_json(work, option_string(&options[OUTPUT]), scan_document(&state));
    }
    return done ? TOOL_DONE : tool_report(work.failure);
}
