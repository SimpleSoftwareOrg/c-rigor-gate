#include "structure_shared.h"

#include <string.h>

static const char *const plain_names[] = {"declared_types", "linked", "names"};
static const char *const house_names[STRUCTURE_SHARED_LISTS] = {"declared_types", "house_facts", "linked", "names"};

bool structure_shares_rows(const struct json_value *document)
{
    return json_get_literal(document, "shared") != NULL;
}

static bool is_array(const struct facts_reader *reader, const struct json_value *value, const char *kind)
{
    return (value != NULL && value->kind == JSON_ARRAY) || facts_fail_with(reader, kind, " must be a list in a file with shared rows");
}

static bool parse_rows(const struct facts_reader *reader, const struct json_value *tables, const char *kind, struct structure_shared_list *list)
{
    const struct json_value *rows = json_get_literal(tables, kind);
    if (!is_array(reader, rows, kind) || !structure_records(reader, rows, kind, &list->rows)) {
        return false;
    }
    list->used = arena_allocate(reader->arena, (rows->count + 1) * sizeof *list->used);
    memset(list->used, 0, (rows->count + 1) * sizeof *list->used);
    return true;
}

bool structure_shared_parse(const struct facts_reader *reader, const struct json_value *document, struct structure_shared *shared)
{
    const struct json_value *tables = json_get_literal(document, "shared");
    memset(shared, 0, sizeof *shared);
    if (!structure_shares_rows(document)) {
        return true;
    }
    shared->given = true;
    shared->is_house = json_number_equals(json_get_literal(document, "schema"), STRUCTURE_SCHEMA_HOUSE);
    const char *const *names = shared->is_house ? house_names : plain_names;
    size_t count = shared->is_house ? STRUCTURE_SHARED_LISTS : 3;
    if (!structure_exact(reader, tables, (struct name_list){names, count}, "shared")) {
        return false;
    }
    for (size_t i = 0; i < count; i++) {
        if (!parse_rows(reader, tables, names[i], &shared->lists[i])) {
            return false;
        }
    }
    return true;
}

static struct structure_shared_list *list_of(struct structure_shared *shared, const char *kind)
{
    const char *const *names = shared->is_house ? house_names : plain_names;
    size_t count = shared->is_house ? STRUCTURE_SHARED_LISTS : 3;
    size_t position = 0;
    while (position + 1 < count && strcmp(names[position], kind) != 0) {
        position++;
    }
    return &shared->lists[position];
}

static bool shared_record(const struct json_value *place, const struct structure_shared_list *list, struct structure_fact *fact)
{
    if (!facts_is_number(place) || (unsigned long long)place->integer >= list->rows.count) {
        return false;
    }
    *fact = list->rows.items[place->integer];
    list->used[place->integer] = true;
    return true;
}

bool structure_shared_records(const struct facts_reader *reader, const struct structure_entry *entry, const char *kind, struct structure_facts *facts)
{
    const struct json_value *places = json_get_literal(entry->value, kind);
    bool house = strcmp(kind, "house_facts") == 0;
    if (!entry->shared->given || (house && !entry->shared->is_house)) {
        return structure_records(reader, places, kind, facts);
    }
    *facts = (struct structure_facts){NULL, 0};
    if ((house && places == NULL) || !is_array(reader, places, kind)) {
        return house && places == NULL;
    }
    facts->items = arena_allocate(reader->arena, (places->count + 1) * sizeof *facts->items);
    for (size_t i = 0; i < places->count; i++) {
        if (!shared_record(places->items[i], list_of(entry->shared, kind), &facts->items[i])) {
            return facts_fail_with(reader, kind, " has a place without a shared row");
        }
        facts->count++;
    }
    return true;
}

bool structure_shared_all_used(const struct facts_reader *reader, const struct structure_shared *shared)
{
    const char *const *names = shared->is_house ? house_names : plain_names;
    size_t count = shared->is_house ? STRUCTURE_SHARED_LISTS : 3;
    for (size_t i = 0; shared->given && i < count; i++) {
        const struct structure_shared_list *list = &shared->lists[i];
        for (size_t row = 0; row < list->rows.count; row++) {
            if (!list->used[row]) {
                return facts_fail_with(reader, names[i], " has a shared row that no unit lists");
            }
        }
    }
    return true;
}
