#include "promises_output.h"

#include "file_io.h"
#include "json_write.h"

static struct json_value *lines_json(struct arena *arena, struct text_list lines)
{
    struct json_value *array = json_sized(arena, JSON_ARRAY, lines.count);
    for (size_t index = 0; index < lines.count; index++) {
        struct text shown = promises_display_text(arena, lines.items[index], true);
        json_append(arena, array, json_string(arena, shown));
    }
    return array;
}

static struct json_value *callers_json(struct arena *arena, const struct promise_entry *entry)
{
    struct json_value *array = json_sized(arena, JSON_ARRAY, entry->caller_count);
    for (size_t index = 0; index < entry->caller_count; index++) {
        struct text shown = promises_display_text(arena, entry->callers[index], false);
        json_append(arena, array, json_string(arena, shown));
    }
    return array;
}

static struct json_value *entry_json(struct arena *arena, const struct promise_entry *entry)
{
    struct json_value *object = json_new(arena, JSON_OBJECT);
    struct text_list empty = {NULL, 0};
    bool has_old = entry->kind == PROMISE_REMOVED || entry->kind == PROMISE_CHANGED;
    bool has_new = entry->kind == PROMISE_NEW || entry->kind == PROMISE_CHANGED;
    struct text_list old_lines = has_old ? entry->old_lines : empty;
    struct text_list new_lines = has_new ? entry->new_lines : empty;
    json_put_literal(arena, object, "callers", callers_json(arena, entry));
    json_put_literal(arena, object, "name", json_string(arena, entry->name));
    json_put_literal(arena, object, "new", lines_json(arena, new_lines));
    json_put_literal(arena, object, "old", lines_json(arena, old_lines));
    json_put_literal(arena, object, "path", json_string(arena, promises_display_text(arena, entry->shown, false)));
    json_put_literal(arena, object, "status", json_string(arena, text_of(entry->word)));
    if (entry->reason.length > 0) {
        json_put_literal(arena, object, "reason",
                         json_string(arena, promises_display_text(arena, entry->reason, false)));
    }
    return object;
}

bool promises_write_json(struct command *command, const struct promise_report *report, const char *path)
{
    if (path == NULL) {
        return true;
    }
    struct arena *arena = command_arena(command);
    struct json_value *document = json_new(arena, JSON_OBJECT);
    struct json_value *array = json_sized(arena, JSON_ARRAY, report->changed_count);
    for (size_t index = 0; index < report->count; index++) {
        if (report->items[index].kind != PROMISE_UNCHANGED) {
            json_append(arena, array, entry_json(arena, &report->items[index]));
        }
    }
    json_put_literal(arena, document, "base", json_string(arena, report->base));
    json_put_literal(arena, document, "head", json_string(arena, report->head));
    json_put_literal(arena, document, "promises", array);
    json_put_literal(arena, document, "schema", json_literal(arena, "promises/1"));
    json_put_literal(arena, document, "unchanged", json_integer(arena, (long long)report->unchanged_count));
    struct text bytes;
    return json_canonical_bytes(arena, document, &bytes, command_failure(command)) &&
           file_write_atomic(arena, path, bytes, command_failure(command));
}
