#include "named_numbers.h"

#include <limits.h>
#include <string.h>

static void keep_number(struct named_numbers *numbers, unsigned identity, struct literal number)
{
    struct arena *arena = numbers->files->work.arena;
    id_map_add(arena, &numbers->index, identity, (unsigned)numbers->values.count);
    struct literal *slot = list_add(arena, &numbers->values, sizeof *slot);
    *slot = number;
}

static struct literal next_number(struct literal number)
{
    bool ends = number.negative && number.magnitude == 1;
    number.magnitude += number.negative ? ULLONG_MAX : 1;
    number.negative = number.negative && !ends;
    return number;
}

static struct literal enumerator_number(const struct node *enumerator, struct literal expected)
{
    for (size_t i = 0; i < enumerator->inner_count; i++) {
        const struct node *value = enumerator->inner[i];
        if (value != NULL && node_is(value, NODE_TEXT_VALUE)) {
            return literal_number(value->value);
        }
    }
    return expected;
}

static void note_enum(struct named_numbers *numbers, const struct node *node)
{
    struct names *names = numbers->files->names;
    struct literal next = {true, false, false, 0};
    struct literal most = {true, false, false, 0};
    for (size_t i = 0; i < node->inner_count; i++) {
        const struct node *enumerator = node->inner[i];
        if (enumerator == NULL || enumerator->kind != KIND_ENUMERATOR) {
            continue;
        }
        struct literal number = enumerator_number(enumerator, next);
        keep_number(numbers, enumerator->identity, number);
        most.negative = most.negative || number.negative || !number.known;
        most.magnitude = number.magnitude > most.magnitude ? number.magnitude : most.magnitude;
        next = next_number(number);
    }
    if (node->name.length > 0) {
        id_map_add(numbers->files->work.arena, &numbers->enums, names_add_joined(names, "enum ", node->name), (unsigned)numbers->most.count);
    }
    struct literal *slot = list_add(numbers->files->work.arena, &numbers->most, sizeof *slot);
    *slot = most;
}

static struct text unqualified(struct text type)
{
    struct text qualifier = text_of("const ");
    if (!text_starts_with(type, qualifier)) {
        return type;
    }
    struct text rest = {type.bytes + qualifier.length, type.length - qualifier.length};
    return rest;
}

static const unsigned *enum_slot(const struct named_numbers *numbers, struct text type)
{
    return id_map_value(&numbers->enums, names_find(numbers->files->names, unqualified(type)));
}

static void note_typedef(struct named_numbers *numbers, const struct node *node)
{
    struct names *names = numbers->files->names;
    const unsigned *named = enum_slot(numbers, node->type);
    bool unnamed = named == NULL && numbers->most.count > 0 && text_starts_with(node->type, text_of("enum "));
    if (named != NULL || unnamed) {
        unsigned slot = unnamed ? (unsigned)numbers->most.count - 1 : *named;
        id_map_add(numbers->files->work.arena, &numbers->enums, names_add(names, node->name), slot);
    }
}

static void note_variable(struct named_numbers *numbers, const struct node *node)
{
    const struct node *value = node_is(node, NODE_HAS_INITIALIZER) ? node_first_child(node) : NULL;
    unsigned long long number = 0;
    if (text_starts_with(node->type, text_of("const ")) && value != NULL && number_of(numbers, value, &number)) {
        struct literal kept = {true, false, false, number};
        keep_number(numbers, node->identity, kept);
    }
}

void named_numbers_note(struct named_numbers *numbers, const struct node *node)
{
    if (node->kind == KIND_ENUM) {
        note_enum(numbers, node);
    } else if (node->kind == KIND_TYPEDEF) {
        note_typedef(numbers, node);
    } else if (node->kind == KIND_VARIABLE) {
        note_variable(numbers, node);
    }
}

void named_numbers_open(struct named_numbers *numbers, struct unit_files *files, const struct node *root)
{
    memset(numbers, 0, sizeof *numbers);
    numbers->files = files;
    for (size_t i = 0; i < root->inner_count; i++) {
        const struct node *node = root->inner[i];
        if (node != NULL) {
            named_numbers_note(numbers, node);
        }
        for (size_t j = 0; node != NULL && node->kind == KIND_RECORD && j < node->inner_count; j++) {
            if (node->inner[j] != NULL) {
                named_numbers_note(numbers, node->inner[j]);
            }
        }
    }
}

static bool take(const struct literal *literal, unsigned long long *number)
{
    *number = literal->magnitude;
    return literal->known && !literal->huge && (!literal->negative || literal->magnitude == 0);
}

static bool referenced_number(const struct named_numbers *numbers, const struct node *node, unsigned long long *number)
{
    const unsigned *slot = node->referenced == NULL ? NULL : id_map_value(&numbers->index, node->referenced->identity);
    const struct literal *values = numbers->values.items;
    return slot != NULL && take(&values[*slot], number);
}

static bool shifted(bool left_ward, unsigned long long left, unsigned long long right, unsigned long long *number)
{
    bool fits = right < sizeof left * CHAR_BIT;
    *number = !fits ? 0 : left_ward ? left << right : left >> right;
    return fits;
}

static bool joined(struct text operator, unsigned long long left, unsigned long long right, unsigned long long *number)
{
    if (text_is(operator, "<<") || text_is(operator, ">>")) {
        return shifted(text_is(operator, "<<"), left, right, number);
    }
    if (text_is(operator, "-")) {
        *number = left - right;
        return left >= right;
    }
    bool adds = text_is(operator, "+");
    bool either = text_is(operator, "|");
    *number = adds ? left + right : either ? (left | right) : left & right;
    return adds || either || text_is(operator, "&");
}

static const struct node *uncast(const struct node *node)
{
    while (node != NULL && (node->kind == KIND_PARENTHESES || node->kind == KIND_IMPLICIT_CAST || node->kind == KIND_EXPLICIT_CAST)) {
        node = node_first_child(node);
    }
    return node;
}

static bool calculated_number(const struct named_numbers *numbers, const struct node *node, unsigned long long *number)
{
    unsigned long long left = 0;
    unsigned long long right = 0;
    return number_of(numbers, node->inner[0], &left) && number_of(numbers, node->inner[1], &right) &&
           joined(node->operator, left, right, number);
}

bool number_of(const struct named_numbers *numbers, const struct node *node, unsigned long long *number)
{
    const struct node *bare = uncast(node);
    if (bare == NULL) {
        return false;
    }
    if (bare->kind == KIND_INTEGER_LITERAL || bare->kind == KIND_CHARACTER_LITERAL) {
        struct literal literal = literal_of(bare);
        return take(&literal, number);
    }
    if (bare->kind == KIND_DECLARATION_REFERENCE) {
        return referenced_number(numbers, bare, number);
    }
    return bare->kind == KIND_BINARY && bare->inner_count == 2 && calculated_number(numbers, bare, number);
}

bool enum_most(const struct named_numbers *numbers, struct text type, unsigned long long *most)
{
    const unsigned *slot = enum_slot(numbers, type);
    const struct literal *kept = numbers->most.items;
    return slot != NULL && take(&kept[*slot], most);
}
