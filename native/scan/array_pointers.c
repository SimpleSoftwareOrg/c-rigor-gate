#include "c_types.h"

#include "type_expand.h"

enum { ARRAY_POINTER_MARKS = 3, TYPEDEF_STEP_LIMIT = 200 };

static const struct type_tokens unread = {NULL, 0, false};

struct type_tokens c_type_written_tokens(struct c_types *types, struct text type)
{
    struct arena *arena = types->work.arena;
    struct text plain = type_without_unnamed(arena, type_without_attributes(arena, type));
    return type_split(&types->vocabulary, arena, plain);
}

static bool mark_at(const struct c_types *types, const struct type_tokens *tokens, size_t place, enum type_mark mark)
{
    return place < tokens->count && is_mark(&types->vocabulary, tokens->items[place], mark);
}

static size_t extents_start(const struct c_types *types, const struct type_tokens *tokens)
{
    size_t start = tokens->count;
    while (start > 0 && mark_at(types, tokens, start - 1, MARK_CLOSE_BRACKET)) {
        size_t open = start - 1;
        while (open > 0 && is_number_token(&types->vocabulary, tokens->items[open - 1])) {
            open--;
        }
        if (open == 0 || !mark_at(types, tokens, open - 1, MARK_OPEN_BRACKET)) {
            return start;
        }
        start = open - 1;
    }
    return start;
}

static const unsigned *typedef_of(const struct c_types *types, const struct type_tokens *tokens)
{
    bool single = tokens->count == 1 && !is_type_word(&types->vocabulary, tokens->items[0]);
    return single ? id_map_value(&types->typedefs, tokens->items[0]) : NULL;
}

struct type_tokens c_type_element(struct c_types *types, struct type_tokens tokens, bool *array)
{
    for (size_t i = 0; tokens.known && i < TYPEDEF_STEP_LIMIT; i++) {
        size_t start = extents_start(types, &tokens);
        *array = *array || start < tokens.count;
        tokens.count = start;
        const unsigned *written = typedef_of(types, &tokens);
        if (written == NULL) {
            return tokens;
        }
        if (*written == NAME_NONE) {
            return unread;
        }
        tokens = c_type_written_tokens(types, names_spelling(types->names, *written));
    }
    return unread;
}

static struct type_tokens pointed_element(struct c_types *types, struct text type)
{
    struct type_tokens tokens = c_type_written_tokens(types, type);
    size_t open = find_mark(&types->vocabulary, &tokens, MARK_OPEN_PARENTHESIS);
    size_t extents = open + ARRAY_POINTER_MARKS;
    bool spelled = mark_at(types, &tokens, open + 1, MARK_STAR) && mark_at(types, &tokens, open + 2, MARK_CLOSE_PARENTHESIS);
    bool array = spelled && extents < tokens.count && extents_start(types, &tokens) == extents;
    bool named = tokens.count == 2 && mark_at(types, &tokens, 1, MARK_STAR);
    if (!tokens.known || (!array && !named)) {
        return unread;
    }
    struct type_tokens element = c_type_element(types, tokens_part(&tokens, 0, array ? open : 1), &array);
    return array ? element : unread;
}

enum data_proof c_type_read_array_pointer(struct c_types *types, struct text type)
{
    struct type_tokens element = pointed_element(types, type);
    struct list written = {NULL, 0, 0};
    if (!element.known || element.count == 0) {
        return DATA_UNREAD;
    }
    unsigned *slot = list_add(types->work.arena, &written, sizeof *slot);
    *slot = names_add(types->names, tokens_joined(&types->vocabulary, types->work.arena, &element));
    return c_type_read_data(types, &written).proof;
}
