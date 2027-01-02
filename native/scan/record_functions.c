#include "record_functions.h"

static bool member_may_hold(struct unit_scan *scan, unsigned type)
{
    const struct type_facts *facts = c_type_shape(&scan->types, type);
    if (facts->shape == SHAPE_RECORD) {
        return record_may_hold_functions(scan, facts->shape_name);
    }
    return facts->shape != SHAPE_PLAIN || names_spelling(scan->files->names, type).length == 0;
}

bool record_may_hold_functions(struct unit_scan *scan, unsigned record)
{
    const unsigned *known = id_map_value(&scan->function_records, record);
    if (known != NULL) {
        return *known != 0;
    }
    struct list members = {NULL, 0, 0};
    id_map_add(scan->work.arena, &scan->function_records, record, 1);
    bool holds = !c_type_add_members(&scan->types, record, &members);
    const unsigned *types = members.items;
    for (size_t i = 0; i < members.count && !holds; i++) {
        holds = member_may_hold(scan, types[i]);
    }
    *id_map_value(&scan->function_records, record) = holds ? 1 : 0;
    return holds;
}

static void add_held(struct unit_scan *scan, unsigned outer, struct json_value *pairs)
{
    struct arena *arena = scan->work.arena;
    struct names *names = scan->files->names;
    struct list members = {NULL, 0, 0};
    (void)c_type_add_members(&scan->types, outer, &members);
    const unsigned *types = members.items;
    for (size_t i = 0; i < members.count; i++) {
        const struct type_facts *facts = c_type_shape(&scan->types, types[i]);
        if (facts->shape == SHAPE_RECORD && record_may_hold_functions(scan, facts->shape_name)) {
            json_append(arena, pairs, json_string(arena, names_spelling(names, outer)));
            json_append(arena, pairs, json_string(arena, names_spelling(names, facts->shape_name)));
        }
    }
}

struct json_value *records_held(struct unit_scan *scan)
{
    struct json_value *pairs = json_new(scan->work.arena, JSON_ARRAY);
    for (size_t i = 0; i < scan->own_records.pairs.count; i++) {
        add_held(scan, id_map_key(&scan->own_records, i), pairs);
    }
    return pairs;
}
