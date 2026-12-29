#include "cast_classes.h"

#include "expressions.h"
#include "integer_shapes.h"

static bool is_function_pointer(const struct type_vocabulary *vocabulary, const struct type_tokens *tokens)
{
    for (size_t i = 1; i < tokens->count; i++) {
        if (is_mark(vocabulary, tokens->items[i - 1], MARK_CLOSE_PARENTHESIS) &&
            is_mark(vocabulary, tokens->items[i], MARK_OPEN_PARENTHESIS)) {
            return true;
        }
    }
    return false;
}

static bool is_pointer(const struct type_vocabulary *vocabulary, const struct type_tokens *tokens)
{
    return tokens->count > 0 && is_mark(vocabulary, tokens->items[tokens->count - 1], MARK_STAR);
}

static bool points_to_plain(const struct type_vocabulary *vocabulary, const struct type_tokens *tokens)
{
    static const char *const plain[] = {"void", "char", "signed_char", "unsigned_char"};
    for (size_t i = 0; tokens->count == 2 && i < sizeof plain / sizeof plain[0]; i++) {
        if (text_is(names_spelling(vocabulary->names, tokens->items[0]), plain[i])) {
            return true;
        }
    }
    return false;
}

static const char *object_cast_class(const struct type_vocabulary *vocabulary, const struct type_tokens *from,
                                     const struct type_tokens *into)
{
    if (!is_pointer(vocabulary, from) || !is_pointer(vocabulary, into) || points_to_plain(vocabulary, into)) {
        return NULL;
    }
    if (points_to_plain(vocabulary, from)) {
        return "byte-to-object";
    }
    return type_tokens_equal(from, into) ? NULL : "unrelated-object";
}

static bool has_parenthesis(const struct type_vocabulary *vocabulary, const struct type_tokens *tokens)
{
    return find_mark(vocabulary, tokens, MARK_OPEN_PARENTHESIS) < tokens->count;
}

static const char *bit_cast_class(const struct type_vocabulary *vocabulary, const struct type_tokens *from, const struct type_tokens *into)
{
    if (!from->known || !into->known) {
        return "unknown-pointer";
    }
    if (is_function_pointer(vocabulary, from) || is_function_pointer(vocabulary, into)) {
        return "function-pointer";
    }
    bool array = has_parenthesis(vocabulary, from) || has_parenthesis(vocabulary, into);
    return array ? "unrelated-object" : object_cast_class(vocabulary, from, into);
}

const char *pointer_cast_class(struct c_types *types, const struct node *cast, const struct node *source)
{
    if (cast->cast != CAST_BITS) {
        return cast->cast == CAST_INTEGER_TO_POINTER ? "integer-to-pointer" : "pointer-to-integer";
    }
    struct type_tokens from = c_type_tokens(types, node_type(source));
    struct type_tokens into = c_type_tokens(types, node_type(cast));
    return bit_cast_class(&types->vocabulary, &from, &into);
}

static bool fits(const struct literal *literal, const struct integer_shape *shape)
{
    if (shape->bits == 1 || !literal->known || literal->huge) {
        return is_zero_or_one(literal);
    }
    unsigned long long high = integer_shape_most(shape);
    bool negative = literal->negative && literal->magnitude > 0;
    return negative ? shape->is_signed && literal->magnitude <= high + 1 : literal->magnitude <= high;
}

static const char *integral_cast_class(struct c_types *types, const struct node *cast, const struct node *source)
{
    const struct integer_shape *target = integer_shape_of(types, node_type(cast));
    const struct integer_shape *origin = integer_shape_of(types, node_type(source));
    struct literal literal = literal_of(source);
    if (target != NULL && text_is(text_of(target->spelling), "enum")) {
        return "to-enum";
    }
    if (cast->cast == CAST_INTEGER_TO_BOOLEAN) {
        return is_zero_or_one(&literal) ? NULL : "to-bool";
    }
    if (target == NULL || origin == NULL) {
        return "unknown-int";
    }
    return !fits(&literal, target) && target->bits < origin->bits ? "narrowing" : NULL;
}

const char *integer_cast_class(struct c_types *types, const struct node *cast, const struct node *source)
{
    if (cast->cast == CAST_FLOAT_TO_INTEGER) {
        return "float-to-int";
    }
    return cast->cast == CAST_FLOAT_TO_BOOLEAN ? "to-bool" : integral_cast_class(types, cast, source);
}
