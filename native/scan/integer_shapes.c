#include "integer_shapes.h"

#include <limits.h>

static const struct integer_shape integer_shapes[] = {
    {"_Bool", 1, false},         {"char", 8, true},       {"signed_char", 8, true},     {"unsigned_char", 8, false},
    {"short", 16, true},         {"unsigned_short", 16, false}, {"int", 32, true},      {"unsigned_int", 32, false},
    {"long", 64, true},          {"unsigned_long", 64, false}, {"long_long", 64, true}, {"unsigned_long_long", 64, false},
    {"enum", 32, false},
};

const struct integer_shape *integer_shape_of(struct c_types *types, struct text type)
{
    struct type_tokens tokens = c_type_tokens(types, type);
    for (size_t i = 0; tokens.known && tokens.count == 1 && i < sizeof integer_shapes / sizeof integer_shapes[0]; i++) {
        if (text_is(names_spelling(types->names, tokens.items[0]), integer_shapes[i].spelling)) {
            return &integer_shapes[i];
        }
    }
    return NULL;
}

unsigned long long integer_shape_most(const struct integer_shape *shape)
{
    unsigned long long all = ULLONG_MAX >> (sizeof all * CHAR_BIT - shape->bits);
    return shape->is_signed ? all >> 1 : all;
}
