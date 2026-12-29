#include "promise_plan_internal.h"

#include "buffer.h"
#include "file_io.h"
#include "json_write.h"
#include "sha256.h"

#include <string.h>

static const char *status_text(enum plan_status status)
{
    static const char *const names[] = {"unchanged", "changed", "added", "removed"};
    return names[status];
}

static struct json_value *nullable_text(struct arena *arena, bool present, struct text value)
{
    return present ? json_string(arena, value) : json_new(arena, JSON_NULL);
}

static struct json_value *unwind_value(struct arena *arena, bool proved, long long unwind)
{
    return proved ? json_integer(arena, unwind) : json_new(arena, JSON_NULL);
}

static struct json_value *old_source_value(struct arena *arena, const struct plan_row *row)
{
    bool present = row->status == PLAN_ADDED ? row->has_old_path : row->status != PLAN_ADDED;
    struct text source = row->has_old_path ? row->old_path : row->path;
    return nullable_text(arena, present, source);
}

static struct json_value *new_source_value(struct arena *arena, const struct plan_row *row)
{
    return nullable_text(arena, row->status != PLAN_REMOVED, row->path);
}

static struct json_value *row_target_value(struct arena *arena, const struct plan_row *row)
{
    struct text target = row->has_new_target ? row->new_target.target : row->old_target.target;
    return json_string(arena, target);
}

static struct json_value *row_sources_value(struct arena *arena, const struct plan_row *row)
{
    struct json_value *sources = json_new(arena, JSON_ARRAY);
    for (size_t index = 0; row->has_new_target && index < row->new_target.source_count; index++) {
        json_append(arena, sources, json_string(arena, row->new_target.sources[index]));
    }
    return sources;
}

static struct json_value *row_json(struct arena *arena, const struct plan_row *row)
{
    bool old_proved = row->has_old_target && row->old_target.prove;
    bool new_proved = row->has_new_target && row->new_target.prove;
    struct json_value *entry = json_new(arena, JSON_OBJECT);
    json_put_text(arena, entry, "path", row->path);
    json_put_literal(arena, entry, "status", json_literal(arena, status_text(row->status)));
    json_put_literal(arena, entry, "target", row_target_value(arena, row));
    json_put_literal(arena, entry, "old_path", nullable_text(arena, row->has_old_path, row->old_path));
    json_put_literal(arena, entry, "old_unwind", unwind_value(arena, old_proved, row->old_target.unwind));
    json_put_literal(arena, entry, "new_unwind", unwind_value(arena, new_proved, row->new_target.unwind));
    json_put_literal(arena, entry, "old_prove", json_boolean(arena, old_proved));
    json_put_literal(arena, entry, "new_prove", json_boolean(arena, new_proved));
    json_put_literal(arena, entry, "old_present", json_boolean(arena, row->status != PLAN_ADDED));
    json_put_literal(arena, entry, "new_present", json_boolean(arena, row->status != PLAN_REMOVED));
    json_put_literal(arena, entry, "old_source", old_source_value(arena, row));
    json_put_literal(arena, entry, "new_source", new_source_value(arena, row));
    json_put_literal(arena, entry, "old_promises", text_set_json(arena, &row->old_names));
    json_put_literal(arena, entry, "new_promises", text_set_json(arena, &row->new_names));
    json_put_literal(arena, entry, "sources", row_sources_value(arena, row));
    return entry;
}

static struct json_value *plan_document(struct plan_build *build)
{
    struct arena *arena = build->grading->arena;
    struct json_value *files = json_new(arena, JSON_ARRAY);
    for (size_t index = 0; index < build->row_count; index++) {
        json_append(arena, files, row_json(arena, &build->rows[index]));
    }
    struct json_value *document = json_new(arena, JSON_OBJECT);
    json_put_literal(arena, document, "schema", json_integer(arena, 1));
    json_put_literal(arena, document, "files", files);
    return document;
}

bool promise_plan_write(struct plan_build *build, struct promise_plan_result *result)
{
    struct arena *arena = build->grading->arena;
    struct buffer text;
    buffer_start(&text, arena);
    result->document = plan_document(build);
    if (!json_write_canonical(&text, result->document, build->grading->failure)) {
        return false;
    }
    result->files = json_get_literal(result->document, "files");
    result->has_files = result->files->count > 0;
    result->sha256 = sha256_text(arena, buffer_text(&text));
    return file_write_atomic(arena, grading_path(build->grading, "judges/promises-plan.json"),
                             buffer_text(&text), build->grading->failure);
}

