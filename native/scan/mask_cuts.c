#include "mask_cuts.h"

#include "bit_work.h"

struct cuts {
    struct conversions *conversions;
    struct bounds bounds;
};

struct target {
    struct text type;
    unsigned long long most;
};

static const struct node *cut_value(const struct cuts *cuts, const struct node *mask, const struct target *target)
{
    const struct named_numbers *numbers = cuts->bounds.numbers;
    unsigned long long number = 0;
    if (number_of(numbers, mask->inner[1], &number)) {
        return number == target->most ? mask->inner[0] : NULL;
    }
    return number_of(numbers, mask->inner[0], &number) && number == target->most ? mask->inner[1] : NULL;
}

static void judge_mask(struct cuts *cuts, const struct trail *place, const struct target *target)
{
    const struct node *value = cut_value(cuts, place->node, target);
    if (value == NULL) {
        return;
    }
    struct bounds bounds = cuts->bounds;
    premises_of_place(bounds.types, place, &bounds.premises);
    struct bound bound = bound_of(&bounds, value);
    bool fits = !bound.negative && bound.most <= target->most;
    if (!fits && !is_bit_work(&bounds, value) && !is_rest_read(&bounds, value)) {
        struct value_cut cut = {place->node, bare_value(bounds.types, value), target->type};
        conversions_note_cut(cuts->conversions, &cut);
    }
}

static void seek_masks(struct cuts *cuts, const struct trail *place, const struct target *target)
{
    const struct node *node = place->node;
    bool wrapped = node->kind == KIND_PARENTHESES || node->kind == KIND_IMPLICIT_CAST;
    if (node->kind == KIND_BINARY && text_is(node->operator, "&")) {
        judge_mask(cuts, place, target);
        return;
    }
    size_t first = node->kind == KIND_CONDITIONAL ? 1 : wrapped ? 0 : node->inner_count;
    for (size_t i = first; i < node->inner_count; i++) {
        struct trail part = {node->inner[i], i, place};
        if (part.node != NULL) {
            seek_masks(cuts, &part, target);
        }
    }
}

static void seek_conversion(struct cuts *cuts, const struct trail *place)
{
    const struct node *node = place->node;
    size_t index = node->kind == KIND_COMPOUND_ASSIGN ? 1 : 0;
    bool converts = node->kind == KIND_COMPOUND_ASSIGN || (node->kind == KIND_IMPLICIT_CAST && node->cast == CAST_INTEGER);
    if (!converts || node->inner_count <= index || node->inner[index] == NULL) {
        return;
    }
    struct trail source = {node->inner[index], index, place};
    const struct integer_shape *into = integer_shape_of(cuts->bounds.types, node_type(node));
    const struct integer_shape *from = integer_shape_of(cuts->bounds.types, node_type(source.node));
    if (into != NULL && from != NULL && into->bits < from->bits) {
        struct target target = {node_type(node), integer_shape_most(into)};
        seek_masks(cuts, &source, &target);
    }
}

static void walk(struct cuts *cuts, struct named_numbers *numbers, const struct trail *place)
{
    named_numbers_note(numbers, place->node);
    seek_conversion(cuts, place);
    for (size_t i = 0; i < place->node->inner_count; i++) {
        struct trail inner = {place->node->inner[i], i, place};
        if (node_has_content(inner.node)) {
            walk(cuts, numbers, &inner);
        }
    }
}

void mask_cuts_note(struct conversions *conversions, const struct node *body)
{
    struct unit_scan *scan = conversions->scan;
    const struct unit_file *origin = body->begin.expansion.file;
    struct cuts cuts = {conversions, {&scan->types, &scan->numbers, body, {NULL, 0, 0}}};
    struct trail place = {body, 0, NULL};
    if (origin == NULL || !origin->gate) {
        walk(&cuts, &scan->numbers, &place);
    }
}
