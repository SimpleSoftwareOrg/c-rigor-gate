#include "catalog_run.h"

#include "buffer.h"

#include <stdlib.h>

enum { PATH_LIMIT = 256 };

static const char *const item_keys[] = {"name", "source", "target", "lock"};

bool catalog_refuse(struct judge_context *context, const char *why, struct text what)
{
    struct buffer message;
    buffer_start(&message, context->arena);
    buffer_add_string(&message, "catalog: ");
    buffer_add_string(&message, why);
    buffer_add_text(&message, what);
    return judge_internal_error(context, buffer_text(&message));
}

static bool is_path_byte(char byte)
{
    return byte > ' ' && byte <= '~' && byte != '\\';
}

static bool is_part(struct text part)
{
    return part.length > 0 && !text_is(part, ".") && !text_is(part, "..");
}

static bool is_relative_path(struct text path)
{
    size_t start = 0;
    if (path.length == 0 || path.length > PATH_LIMIT) {
        return false;
    }
    for (size_t i = 0; i <= path.length; i++) {
        if (i < path.length && !is_path_byte(path.bytes[i])) {
            return false;
        }
        if (i == path.length || path.bytes[i] == '/') {
            if (!is_part((struct text){path.bytes + start, i - start})) {
                return false;
            }
            start = i + 1;
        }
    }
    return true;
}

static bool is_in_tests(struct text path)
{
    size_t start = 0;
    for (size_t i = 0; i < path.length; i++) {
        if (path.bytes[i] == '/' && text_is((struct text){path.bytes + start, i - start}, "tests")) {
            return true;
        }
        start = path.bytes[i] == '/' ? i + 1 : start;
    }
    return false;
}

static bool is_target(struct text target)
{
    bool good = target.length > 2 && target.length <= PATH_LIMIT && text_starts_with(target, text_of("//"));
    for (size_t i = 0; good && i < target.length; i++) {
        good = target.bytes[i] > ' ' && target.bytes[i] <= '~';
    }
    return good;
}

static bool key_text(struct judge_context *context, const struct json_value *table, const char *key, struct text *value)
{
    const struct json_value *found = json_get_literal(table, key);
    if (found == NULL || found->kind != JSON_STRING) {
        return catalog_refuse(context, "a [[catalog]] needs the text ", text_of(key));
    }
    *value = found->string;
    return true;
}

static bool only_keys(struct judge_context *context, const struct json_value *table, const char *const *keys, size_t count)
{
    for (size_t i = 0; i < table->count; i++) {
        bool known = false;
        for (size_t key = 0; key < count; key++) {
            known = known || text_is(table->members[i].key, keys[key]);
        }
        if (!known) {
            return catalog_refuse(context, "unknown key ", table->members[i].key);
        }
    }
    return true;
}

static bool read_keys(struct judge_context *context, const struct json_value *table, struct catalog_item *item)
{
    if (table->kind != JSON_OBJECT) {
        return catalog_refuse(context, "a catalog is not a table", text_of(""));
    }
    return only_keys(context, table, item_keys, sizeof item_keys / sizeof item_keys[0]) && key_text(context, table, "name", &item->name) &&
           key_text(context, table, "source", &item->source) && key_text(context, table, "target", &item->target) &&
           key_text(context, table, "lock", &item->lock);
}

static bool read_item(struct judge_context *context, const struct json_value *table, struct catalog_item *item)
{
    if (!read_keys(context, table, item)) {
        return false;
    }
    if (!catalog_is_name(item->name)) {
        return catalog_refuse(context, "not a catalog name: ", item->name);
    }
    bool source = is_relative_path(item->source) && text_ends_with(item->source, text_of(".c")) && !is_in_tests(item->source);
    bool lock = is_relative_path(item->lock) && text_ends_with(item->lock, text_of(".lock")) && !is_in_tests(item->lock);
    if (!source || !lock || !is_target(item->target)) {
        return catalog_refuse(context, "a path or target outside the layout in ", item->name);
    }
    return true;
}

static int compare_items(const void *left, const void *right)
{
    return text_compare(((const struct catalog_item *)left)->name, ((const struct catalog_item *)right)->name);
}

static bool is_twice(const struct catalog_list *list, size_t index)
{
    const struct catalog_item *item = &list->items[index];
    for (size_t other = 0; other < index; other++) {
        const struct catalog_item *seen = &list->items[other];
        bool same = text_equal(seen->name, item->name) || text_equal(seen->source, item->source) || text_equal(seen->lock, item->lock);
        if (same || text_equal(seen->lock, item->source) || text_equal(seen->source, item->lock)) {
            return true;
        }
    }
    return text_equal(item->source, item->lock);
}

static bool read_items(struct judge_context *context, const struct json_value *items, struct catalog_list *list)
{
    list->items = arena_allocate(context->arena, (items->count + 1) * sizeof *list->items);
    for (size_t i = 0; i < items->count; i++) {
        if (!read_item(context, items->items[i], &list->items[i])) {
            return false;
        }
        list->count++;
    }
    if (list->count > 1) {
        qsort(list->items, list->count, sizeof *list->items, compare_items);
    }
    for (size_t i = 0; i < list->count; i++) {
        if (is_twice(list, i)) {
            return catalog_refuse(context, "two catalogs with one name, source or lock: ", list->items[i].name);
        }
    }
    return true;
}

static bool is_system_word(struct text word)
{
    bool good = word.length > 0 && word.bytes[0] >= 'a' && word.bytes[0] <= 'z';
    for (size_t index = 1; good && index < word.length; index++) {
        char byte = word.bytes[index];
        good = (byte >= 'a' && byte <= 'z') || (byte >= '0' && byte <= '9') || byte == '_';
    }
    return good;
}

static bool is_system_root(struct text root)
{
    return text_starts_with(root, text_of("systems/")) && is_system_word((struct text){root.bytes + 8, root.length - 8});
}

static bool add_pair(struct judge_context *context, const struct json_member *entry, bool systems, struct catalog_pair *out, size_t *count)
{
    bool val_ok = entry->value->kind == JSON_STRING && (systems ? is_system_word(entry->value->string) : is_relative_path(entry->value->string));
    bool key_ok = systems ? is_system_root(entry->key) : catalog_is_name(entry->key);
    if (!key_ok || !val_ok) {
        return catalog_refuse(context, systems ? "bad systems entry " : "bad reserved_names entry ", entry->key);
    }
    for (size_t prior = 0; systems && prior < *count; prior++) {
        if (text_equal(out[prior].value, entry->value->string)) {
            return catalog_refuse(context, "system name used twice: ", entry->value->string);
        }
    }
    out[(*count)++] = (struct catalog_pair){entry->key, entry->value->string};
    return true;
}

static bool read_pairs(struct judge_context *context, const struct json_value *table, bool systems, struct catalog_pair **out, size_t *count)
{
    if (table == NULL) {
        return true;
    }
    if (table->kind != JSON_OBJECT) {
        return catalog_refuse(context, systems ? "systems" : "reserved_names", text_of(" must be a table"));
    }
    *out = arena_allocate(context->arena, (table->count + 1) * sizeof **out);
    for (size_t index = 0; index < table->count; index++) {
        if (!add_pair(context, &table->members[index], systems, *out, count)) {
            return false;
        }
    }
    return true;
}

bool catalog_list_read(struct judge_context *context, const char *path, struct catalog_list *list)
{
    enum { CATALOG_LIMIT = 256 };
    static const char *const top_keys[] = {"catalog", "systems", "reserved_names"};
    struct json_value *document = NULL;
    *list = (struct catalog_list){0};
    if (!judge_read_toml(context, path, &document) || !only_keys(context, document, top_keys, 3)) {
        return false;
    }
    const struct json_value *items = json_get_literal(document, "catalog");
    struct json_value *none = json_new(context->arena, JSON_ARRAY);
    items = items == NULL ? none : items;
    if (items->kind != JSON_ARRAY || items->count > CATALOG_LIMIT) {
        return catalog_refuse(context, "catalog must be a list of at most 256 tables", text_of(""));
    }
    const struct json_value *systems = json_get_literal(document, "systems");
    list->has_systems = systems != NULL;
    return read_items(context, items, list) && read_pairs(context, systems, true, &list->systems, &list->system_count) &&
           read_pairs(context, json_get_literal(document, "reserved_names"), false, &list->reserved, &list->reserved_count);
}
