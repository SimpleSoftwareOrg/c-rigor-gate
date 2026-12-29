#include "handed_types.h"

#include "expressions.h"
#include "pytext.h"

static bool is_record_word(const struct type_vocabulary *vocabulary, unsigned token)
{
    return token == vocabulary->words[WORD_STRUCT] || token == vocabulary->words[WORD_UNION];
}

static bool names_only_plain(struct c_types *types, unsigned function)
{
    const struct type_vocabulary *vocabulary = &types->vocabulary;
    struct text spelling = names_spelling(types->names, function);
    struct type_tokens tokens = type_split(vocabulary, types->work.arena, spelling);
    bool plain = !text_contains(spelling, "( *");
    for (size_t i = 0; plain && i + 1 < tokens.count; i++) {
        if (is_record_word(vocabulary, tokens.items[i])) {
            const struct type_tokens record = {tokens.items + i, 2, true};
            unsigned name = names_add(types->names, tokens_joined(vocabulary, types->work.arena, &record));
            plain = c_type_read_behind(types, name)->proof == DATA_PROVED;
        }
    }
    return plain;
}

static bool is_plain_callback(struct c_types *types, unsigned function)
{
    if (!id_map_has(&types->plain_index, function)) {
        id_map_add(types->work.arena, &types->plain_index, function, names_only_plain(types, function) ? 1 : 0);
    }
    return *id_map_value(&types->plain_index, function) == 1;
}

static void note_function(struct c_types *types, unsigned function, struct handed_types *handed)
{
    struct list one = {&function, 1, 1};
    c_type_add_all(types, &handed->functions, &one);
    handed->untold = handed->untold || !is_plain_callback(types, function);
}

static void note_object(struct c_types *types, unsigned type, struct handed_types *handed)
{
    const struct data_reading *reading = c_type_read_behind(types, type);
    const unsigned *functions = reading->functions.items;
    handed->untold = handed->untold || reading->proof == DATA_UNREAD;
    for (size_t i = 0; i < reading->functions.count; i++) {
        note_function(types, functions[i], handed);
    }
}

static void note_type(struct c_types *types, struct text type, struct handed_types *handed)
{
    const struct json_value *function = c_type_function(types, type, false);
    unsigned name = names_add(types->names, type);
    const struct type_facts *facts = c_type_shape(types, name);
    if (function->kind == JSON_STRING) {
        note_function(types, names_add(types->names, function->string), handed);
    } else if (facts->shape == SHAPE_FUNCTION) {
        note_function(types, facts->shape_name, handed);
    } else {
        note_object(types, name, handed);
    }
}

static bool names_every_parameter(struct c_types *types, const struct node *function)
{
    const struct json_value *type = c_type_function(types, node_type(function), false);
    return type->kind == JSON_STRING && !text_ends_with(type->string, text_of("... )")) && !text_ends_with(type->string, text_of("( )"));
}

static bool is_opened(const struct node *node)
{
    static const enum node_kind closed[] = {KIND_CALL, KIND_MEMBER, KIND_SUBSCRIPT, KIND_TYPE_TRAIT, KIND_DECLARATION_REFERENCE};
    for (size_t i = 0; i < sizeof closed / sizeof closed[0]; i++) {
        if (node->kind == closed[i]) {
            return false;
        }
    }
    return true;
}

static void push(struct arena *arena, struct list *stack, const struct node *node)
{
    if (node != NULL) {
        const struct node **slot = list_add(arena, stack, sizeof *slot);
        *slot = node;
    }
}

static void note_argument(struct c_types *types, const struct node *argument, struct handed_types *handed)
{
    struct list stack = {NULL, 0, 0};
    push(types->work.arena, &stack, argument);
    while (stack.count > 0) {
        const struct node *const *nodes = stack.items;
        const struct node *node = nodes[--stack.count];
        if (node_type(node).length > 0) {
            note_type(types, node_type(node), handed);
        }
        for (size_t i = 0; is_opened(node) && i < node->inner_count; i++) {
            push(types->work.arena, &stack, node->inner[i]);
        }
    }
}

void handed_types_note(struct unit_scan *scan, struct node *call, const struct node *function, struct handed_types *handed)
{
    const struct node *callee = node_first_child(call);
    handed->untold = handed->untold || !names_every_parameter(&scan->types, function);
    for (size_t i = 0; i < call->inner_count; i++) {
        if (call->inner[i] != callee && call->inner[i] != NULL) {
            note_argument(&scan->types, call->inner[i], handed);
        }
    }
}

struct json_value *handed_types_json(struct unit_scan *scan, const struct handed_types *handed)
{
    struct type_set functions = type_set_of(&scan->types, &handed->functions);
    return type_set_json(scan, handed->untold || functions.count == 0 ? NULL : &functions);
}
