#include "handed_types.h"

#include "expressions.h"
#include "pytext.h"

static void note_function(struct c_types *types, unsigned function, struct handed_types *handed)
{
    struct list one = {&function, 1, 1};
    c_type_add_all(types, &handed->functions, &one);
    handed->untold = handed->untold || text_contains(names_spelling(types->names, function), "( *");
}

static struct text without_stars(struct c_types *types, struct text type)
{
    struct type_tokens tokens = c_type_tokens(types, type);
    while (tokens.count > 0 && is_mark(&types->vocabulary, tokens.items[tokens.count - 1], MARK_STAR)) {
        tokens.count--;
    }
    return tokens_joined(&types->vocabulary, types->work.arena, &tokens);
}

static void note_record(struct c_types *types, unsigned record, struct handed_types *handed)
{
    const struct list written = {&record, 1, 1};
    const struct data_reading reading = c_type_read_data(types, &written);
    const unsigned *functions = reading.functions.items;
    handed->untold = handed->untold || reading.proof == DATA_UNREAD;
    for (size_t i = 0; i < reading.functions.count; i++) {
        note_function(types, functions[i], handed);
    }
}

static void note_object(struct c_types *types, struct text type, struct handed_types *handed)
{
    unsigned object = names_add(types->names, without_stars(types, type));
    enum type_shape shape = c_type_shape(types, object)->shape;
    if (shape == SHAPE_RECORD || shape == SHAPE_UNNAMED_RECORD) {
        note_record(types, object, handed);
    }
}

static void note_type(struct c_types *types, struct text type, struct handed_types *handed)
{
    const struct json_value *function = c_type_function(types, type, false);
    const struct type_facts *facts = c_type_shape(types, names_add(types->names, type));
    if (function->kind == JSON_STRING) {
        note_function(types, names_add(types->names, function->string), handed);
    } else if (facts->shape == SHAPE_FUNCTION) {
        note_function(types, facts->shape_name, handed);
    } else if (facts->shape == SHAPE_UNKNOWN) {
        handed->untold = true;
    } else {
        note_object(types, type, handed);
    }
}

static bool names_every_parameter(struct c_types *types, const struct node *function)
{
    const struct json_value *type = c_type_function(types, node_type(function), false);
    return type->kind == JSON_STRING && !text_ends_with(type->string, text_of("... )")) && !text_ends_with(type->string, text_of("( )"));
}

void handed_types_note(struct unit_scan *scan, struct node *call, const struct node *function, struct handed_types *handed)
{
    const struct node *callee = node_first_child(call);
    handed->untold = handed->untold || !names_every_parameter(&scan->types, function);
    for (size_t i = 0; i < call->inner_count; i++) {
        struct node *argument = call->inner[i] == callee ? NULL : call->inner[i];
        while (argument != NULL) {
            note_type(&scan->types, node_type(argument), handed);
            argument = peel_once(argument);
        }
    }
}

struct json_value *handed_types_json(struct unit_scan *scan, const struct handed_types *handed)
{
    struct type_set functions = type_set_of(&scan->types, &handed->functions);
    return type_set_json(scan, handed->untold || functions.count == 0 ? NULL : &functions);
}
