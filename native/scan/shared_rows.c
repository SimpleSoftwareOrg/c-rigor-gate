#include "shared_rows.h"

#include "json_write.h"

static const char *const shared_lists[] = {"declared_types", "linked", "names"};

struct row_table {
    struct work work;
    struct json_value *rows;
    struct json_value *places;
    struct buffer spelling;
};

static bool place_of(struct row_table *table, struct json_value *row, struct json_value **place)
{
    struct arena *arena = table->work.arena;
    table->spelling.length = 0;
    if (!json_write_canonical(&table->spelling, row, table->work.failure)) {
        return false;
    }
    struct text spelled = buffer_text(&table->spelling);
    *place = json_get(table->places, spelled);
    if (*place == NULL) {
        *place = json_integer(arena, (long long)table->rows->count);
        json_append(arena, table->rows, row);
        json_put(arena, table->places, (struct text){arena_copy(arena, spelled.bytes, spelled.length), spelled.length}, *place);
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

static bool share_kind(struct work work, const struct json_value *units, const char *kind, struct json_value **rows)
{
    struct row_table table = {work, json_new(work.arena, JSON_ARRAY), json_new(work.arena, JSON_OBJECT), {NULL, NULL, 0, 0}};
    buffer_start(&table.spelling, work.arena);
    for (size_t i = 0; i < units->count; i++) {
        if (!share_list(&table, json_get_literal(units->items[i], kind))) {
            return false;
        }
    }
    *rows = table.rows;
    return true;
}

bool share_unit_rows(struct work work, const struct json_value *units, struct json_value **shared)
{
    *shared = json_new(work.arena, JSON_OBJECT);
    for (size_t i = 0; i < sizeof shared_lists / sizeof shared_lists[0]; i++) {
        struct json_value *rows = NULL;
        if (!share_kind(work, units, shared_lists[i], &rows)) {
            return false;
        }
        json_put_literal(work.arena, *shared, shared_lists[i], rows);
    }
    return true;
}
