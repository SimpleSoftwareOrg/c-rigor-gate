#include "count_rooms.h"

#include "pytext.h"
#include "settled_value.h"

#include <string.h>

static bool is_wrapper(const struct node *node)
{
    return node->kind == KIND_PARENTHESES || node->kind == KIND_IMPLICIT_CAST || node->kind == KIND_EXPLICIT_CAST;
}

bool is_count_type(struct c_types *types, struct text type)
{
    const struct integer_shape *shape = integer_shape_of(types, type);
    return shape != NULL && !text_is(text_of(shape->spelling), "_Bool") && !text_is(text_of(shape->spelling), "enum");
}

static bool is_byte(struct c_types *types, struct text element)
{
    static const char *const bytes[] = {"void", "char", "signed_char", "unsigned_char"};
    struct type_tokens tokens = c_type_tokens(types, element);
    bool found = false;
    for (size_t i = 0; tokens.known && tokens.count == 1 && i < sizeof bytes / sizeof bytes[0]; i++) {
        found = found || text_is(names_spelling(types->names, tokens.items[0]), bytes[i]);
    }
    return found;
}

static bool holds_rows(struct c_types *types, const struct node *argument)
{
    struct text type = argument->type;
    struct text fixed = text_of("const ");
    if (text_contains(type, "(*)[")) {
        return !text_starts_with(type, fixed);
    }
    if (!text_ends_with(type, text_of("*")) || text_contains(type, "(")) {
        return false;
    }
    struct text element = pytext_strip(text_slice(type, 0, type.length - 1));
    bool nested = text_contains(element, "*");
    bool written = nested ? !text_ends_with(element, text_of("const")) : !text_starts_with(element, fixed);
    return written && (nested || !is_byte(types, element));
}

static bool is_fill(struct c_types *types, const struct node *call, size_t place)
{
    const struct node *array = call->inner[place];
    const struct node *room = call->inner[place + 1];
    return array != NULL && room != NULL && holds_rows(types, array) && is_count_type(types, node_type(room));
}

static bool may_fill(struct c_types *types, const struct node *node)
{
    return node->kind == KIND_CALL && node->inner_count > 2 && is_count_type(types, node_type(node));
}

static bool fills_any(struct c_types *types, const struct node *node)
{
    bool fills = false;
    for (size_t i = 1; !fills && may_fill(types, node) && i + 1 < node->inner_count; i++) {
        fills = is_fill(types, node, i);
    }
    return fills;
}

static bool is_loop(const struct node *node)
{
    return node->kind == KIND_FOR || node->kind == KIND_WHILE || node->kind == KIND_DO;
}

static bool is_step(const struct node *node)
{
    return node->kind == KIND_BINARY && text_is(node->operator, "+") && text_ends_with(node->type, text_of("*"));
}

static bool is_read(const struct node *node)
{
    return (node->kind == KIND_SUBSCRIPT || is_step(node)) && node->inner_count == 2 && node->inner[0] != NULL && node->inner[1] != NULL;
}

static bool is_whole(const struct node *node)
{
    static const size_t needed[NODE_KIND_COUNT] = {[KIND_BINARY] = 2, [KIND_COMPOUND_ASSIGN] = 2, [KIND_SUBSCRIPT] = 2, [KIND_CONDITIONAL] = 3, [KIND_CALL] = 1,
                                                   [KIND_UNARY] = 1,  [KIND_MEMBER] = 1,          [KIND_IF] = 2,        [KIND_WHILE] = 2,       [KIND_DO] = 2,
                                                   [KIND_FOR] = 5};
    bool whole = node->inner_count >= needed[node->kind];
    size_t parts = node->kind == KIND_FOR ? 0 : node->kind == KIND_CALL ? node->inner_count : needed[node->kind];
    for (size_t i = 0; whole && i < parts; i++) {
        whole = node_has_content(node->inner[i]);
    }
    return whole;
}

static void look(struct unit_scan *unit, const struct node *node, bool looped, struct count_presence *presence)
{
    bool inside = looped || is_loop(node);
    presence->loops = presence->loops || inside;
    presence->damaged = presence->damaged || !is_whole(node);
    presence->reads = presence->reads || (inside && is_read(node));
    presence->fills = presence->fills || fills_any(&unit->types, node);
    for (size_t i = 0; i < node->inner_count; i++) {
        if (node_has_content(node->inner[i])) {
            look(unit, node->inner[i], inside, presence);
        }
    }
}

struct count_presence count_presence_of(struct unit_scan *unit, const struct node *body)
{
    struct count_presence presence = {false, false, false, false};
    look(unit, body, false, &presence);
    if (presence.damaged && (presence.loops || presence.fills)) {
        work_fail_literal(unit->work, "ScanError", "a node of a function with a loop lacks a part that its kind has");
    }
    return presence;
}

static void add_place(struct count_index *index, struct list *places, const struct trail *place)
{
    const struct trail **slot = list_add(index->unit->work.arena, places, sizeof *slot);
    *slot = place;
}

static void add_change(struct count_index *index, const struct trail *place, const struct node *target)
{
    struct count_change *change = list_add(index->unit->work.arena, &index->changes, sizeof *change);
    *change = (struct count_change){place, target, target == NULL ? place->node->identity : NAME_NONE};
}

static void note_change(struct count_index *index, const struct trail *place)
{
    const struct node *written = written_value(place->node);
    if (place->node->kind == KIND_VARIABLE) {
        add_change(index, place, NULL);
    } else if (written != NULL) {
        while (is_wrapper(written) && node_only_child(written) != NULL) {
            written = node_only_child(written);
        }
        add_change(index, place, written);
    }
}

static void note_fills(struct count_index *index, const struct trail *place)
{
    struct c_types *types = &index->unit->types;
    for (size_t i = 1; may_fill(types, place->node) && i + 1 < place->node->inner_count; i++) {
        if (is_fill(types, place->node, i)) {
            struct count_fill *fill = list_add(index->unit->work.arena, &index->fills, sizeof *fill);
            *fill = (struct count_fill){place, i, index->changes.count};
        }
    }
}

static void note(struct count_index *index, const struct trail *place)
{
    static const char *const comparing[] = {"<", ">", "<=", ">="};
    enum node_kind kind = place->node->kind;
    note_change(index, place);
    note_fills(index, place);
    if (is_read(place->node)) {
        add_place(index, &index->reads, place);
    }
    if (kind == KIND_RETURN) {
        add_place(index, &index->returns, place);
    }
    if (kind == KIND_BINARY && node_operator_is(place->node, comparing, sizeof comparing / sizeof comparing[0])) {
        add_place(index, &index->compares, place);
    }
    index->jumps = index->jumps || kind == KIND_GOTO || kind == KIND_INDIRECT_GOTO;
}

static void walk(struct count_index *index, const struct trail *place)
{
    note(index, place);
    for (size_t i = 0; place->node->kind != KIND_TYPE_TRAIT && i < place->node->inner_count; i++) {
        if (node_has_content(place->node->inner[i])) {
            struct trail *inner = arena_allocate(index->unit->work.arena, sizeof *inner);
            *inner = (struct trail){place->node->inner[i], i, place};
            walk(index, inner);
        }
    }
}

void count_index_open(struct count_index *index, struct unit_scan *unit, const struct node *function)
{
    struct trail *body = arena_allocate(unit->work.arena, sizeof *body);
    memset(index, 0, sizeof *index);
    index->unit = unit;
    index->work = arena_allocate(unit->work.arena, sizeof *index->work);
    *index->work = 0;
    index->function = function;
    *body = (struct trail){node_body(function), 0, NULL};
    walk(index, body);
}

size_t count_parameter(const struct count_index *index, const struct node *value)
{
    size_t place = 0;
    const struct node *named = value->kind == KIND_DECLARATION_REFERENCE ? value->referenced : NULL;
    for (size_t i = 0; named != NULL && i < index->function->inner_count; i++) {
        const struct node *parameter = index->function->inner[i];
        if (parameter == NULL || parameter->kind != KIND_PARAMETER) {
            continue;
        }
        if (parameter->identity == named->identity) {
            return place;
        }
        place++;
    }
    return index->function->inner_count;
}
