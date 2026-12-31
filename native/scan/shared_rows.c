#include "shared_rows.h"

#include "json_write.h"

#include <string.h>

static const char *const plain_lists[] = {"declared_types", "linked", "names"};
static const char *const house_lists[] = {"declared_types", "house_facts", "linked", "names"};

struct row_table {
    struct work work;
    struct json_value *rows;
    struct json_value *places;
    struct buffer spelling;
    bool merge_fixed;
};

static struct json_value *without_fixed(struct arena *arena, const struct json_value *row)
{
    struct json_value *copy = json_new(arena, JSON_OBJECT);
    for (size_t i = 0; i < row->count; i++) {
        if (!text_is(row->members[i].key, "fixed")) {
            json_put(arena, copy, row->members[i].key, row->members[i].value);
        }
    }
    return copy;
}

static bool place_of(struct row_table *table, struct json_value *row, struct json_value **place)
{
    struct arena *arena = table->work.arena;
    const struct json_value *fixed = table->merge_fixed ? json_get_literal(row, "fixed") : NULL;
    struct json_value *key_row = fixed != NULL ? without_fixed(arena, row) : row;
    table->spelling.length = 0;
    if (!json_write_canonical(&table->spelling, key_row, table->work.failure)) {
        return false;
    }
    struct text spelled = buffer_text(&table->spelling);
    *place = json_get(table->places, spelled);
    if (*place == NULL) {
        *place = json_integer(arena, (long long)table->rows->count);
        json_append(arena, table->rows, row);
        json_put(arena, table->places, (struct text){arena_copy(arena, spelled.bytes, spelled.length), spelled.length}, *place);
    } else if (fixed != NULL && fixed->kind == JSON_TRUE) {
        json_put_literal(arena, table->rows->items[(size_t)(*place)->integer], "fixed", json_boolean(arena, true));
    }
    return true;
}

static bool share_list(struct row_table *table, struct json_value *list)
{
    for (size_t i = 0; list != NULL && list->kind == JSON_ARRAY && i < list->count; i++) {
        if (!place_of(table, list->items[i], &list->items[i])) {
            return false;
        }
    }
    return true;
}

static bool share_kind(struct work work, const struct json_value *units, const char *kind, bool house, struct json_value **rows)
{
    bool merge = house && strcmp(kind, "names") == 0;
    struct row_table table = {work, json_new(work.arena, JSON_ARRAY), json_new(work.arena, JSON_OBJECT), {NULL, NULL, 0, 0}, merge};
    buffer_start(&table.spelling, work.arena);
    for (size_t i = 0; i < units->count; i++) {
        if (!share_list(&table, json_get_literal(units->items[i], kind))) {
            return false;
        }
    }
    *rows = table.rows;
    return true;
}

bool share_unit_rows(struct work work, const struct json_value *units, bool house, struct json_value **shared)
{
    const char *const *lists = house ? house_lists : plain_lists;
    size_t count = house ? sizeof house_lists / sizeof house_lists[0] : sizeof plain_lists / sizeof plain_lists[0];
    *shared = json_new(work.arena, JSON_OBJECT);
    for (size_t i = 0; i < count; i++) {
        struct json_value *rows = NULL;
        if (!share_kind(work, units, lists[i], house, &rows)) {
            return false;
        }
        json_put_literal(work.arena, *shared, lists[i], rows);
    }
    return true;
}
