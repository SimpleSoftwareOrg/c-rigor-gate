#include "overlay.h"

#include "file_io.h"
#include "json_files.h"
#include "paths.h"
#include "tool_error.h"

static struct json_value *overlay_root(struct arena *arena, struct text name, struct text contents)
{
    struct json_value *root = json_new(arena, JSON_OBJECT);
    json_put_text(arena, root, "type", text_of("file"));
    json_put_text(arena, root, "name", name);
    json_put_text(arena, root, "external-contents", contents);
    return root;
}

static bool add_roots(struct work work, const struct json_value *paths, const char *contents, struct json_value *roots)
{
    struct json_value *seen = json_new(work.arena, JSON_OBJECT);
    struct text base;
    if (!file_current_directory(work.arena, &base, work.failure)) {
        return false;
    }
    for (size_t i = 0; i < paths->count; i++) {
        if (paths->items[i]->kind != JSON_STRING) {
            return tool_exit_literal(work, "tool.py: a path of a header mutant is not a string");
        }
        struct text name = path_absolute(work.arena, base, paths->items[i]->string);
        if (json_get(seen, name) == NULL) {
            json_set(work.arena, seen, name, json_new(work.arena, JSON_TRUE));
            json_append(work.arena, roots, overlay_root(work.arena, name, text_of(contents)));
        }
    }
    return true;
}

bool overlay_write(struct work work, const char *path, const struct json_value *names, const char *contents)
{
    struct json_value *overlay = json_new(work.arena, JSON_OBJECT);
    struct json_value *roots = json_new(work.arena, JSON_ARRAY);
    if (!add_roots(work, names, contents, roots)) {
        return false;
    }
    json_put_literal(work.arena, overlay, "version", json_integer(work.arena, 0));
    json_put_text(work.arena, overlay, "case-sensitive", text_of("true"));
    json_put_literal(work.arena, overlay, "use-external-names", json_new(work.arena, JSON_FALSE));
    json_put_literal(work.arena, overlay, "roots", roots);
    return json_file_write(work, path, overlay);
}
