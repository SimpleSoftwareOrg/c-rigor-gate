#include "c_types.h"

#include "type_expand.h"

enum object_form { FORM_UNREAD = 0, FORM_SCALAR, FORM_NAMED_RECORD, FORM_UNNAMED_RECORD };

struct data_walk {
    struct list pending;
    struct list functions;
    struct id_map seen;
    bool behind;
};

static bool is_word(const struct c_types *types, unsigned token, enum type_word word)
{
    return types->vocabulary.words[word] == token;
}

static bool is_record_word(const struct c_types *types, unsigned token)
{
    return is_word(types, token, WORD_STRUCT) || is_word(types, token, WORD_UNION);
}

static bool is_scalar_word(const struct c_types *types, unsigned token)
{
    bool tagged = is_record_word(types, token) || is_word(types, token, WORD_ENUM);
    return !tagged && is_type_word(&types->vocabulary, token);
}

static bool is_tag_part(const struct c_types *types, unsigned token)
{
    struct text spelling = names_spelling(types->names, token);
    bool name = starts_alphabetic(spelling) || (spelling.length > 0 && spelling.bytes[0] == '_');
    return !is_type_word(&types->vocabulary, token) && (name || text_is(spelling, ":"));
}

static enum object_form record_form(const struct c_types *types, const struct type_tokens *tokens)
{
    if (is_mark(&types->vocabulary, tokens->items[tokens->count - 1], MARK_UNNAMED)) {
        return FORM_UNNAMED_RECORD;
    }
    bool scoped = find_mark(&types->vocabulary, tokens, MARK_UNNAMED) < tokens->count;
    return tokens->count == 2 && !scoped ? FORM_NAMED_RECORD : FORM_UNREAD;
}

static size_t base_end(const struct c_types *types, const struct type_tokens *tokens, bool scalar)
{
    size_t end = 1;
    while (end < tokens->count && (scalar ? is_scalar_word(types, tokens->items[end]) : is_tag_part(types, tokens->items[end]))) {
        end++;
    }
    return end;
}

static bool only_stars(const struct c_types *types, const struct type_tokens *tokens, size_t start)
{
    size_t end = start;
    while (end < tokens->count && is_mark(&types->vocabulary, tokens->items[end], MARK_STAR)) {
        end++;
    }
    return end == tokens->count;
}

static enum object_form form_of(const struct c_types *types, const struct type_tokens *tokens)
{
    if (!tokens->known || tokens->count == 0) {
        return FORM_UNREAD;
    }
    bool scalar = is_scalar_word(types, tokens->items[0]);
    bool record = is_record_word(types, tokens->items[0]);
    size_t end = base_end(types, tokens, scalar);
    bool named = scalar || (end > 1 && (record || is_word(types, tokens->items[0], WORD_ENUM)));
    if (!named || !only_stars(types, tokens, end)) {
        return FORM_UNREAD;
    }
    return record && end == tokens->count ? record_form(types, tokens) : FORM_SCALAR;
}

static struct type_tokens expanded_tokens(struct c_types *types, struct text type)
{
    const struct typedef_rules rules = {types->work, &types->vocabulary, &types->typedefs};
    return type_expand(&rules, types->work.arena, type);
}

bool c_type_is_unnamed_record(struct c_types *types, struct text type)
{
    bool array = false;
    struct type_tokens element = c_type_element(types, c_type_written_tokens(types, type), &array);
    return form_of(types, &element) == FORM_UNNAMED_RECORD;
}

static size_t without_stars(const struct c_types *types, const struct type_tokens *tokens)
{
    size_t count = tokens->count;
    while (count > 0 && is_mark(&types->vocabulary, tokens->items[count - 1], MARK_STAR)) {
        count--;
    }
    return count;
}

static void follow_pointer(struct c_types *types, struct data_walk *walk, const struct type_tokens *tokens)
{
    const struct type_tokens pointee = {tokens->items, without_stars(types, tokens), true};
    if (walk->behind && pointee.count < tokens->count && is_record_word(types, tokens->items[0])) {
        unsigned *slot = list_add(types->work.arena, &walk->pending, sizeof *slot);
        *slot = names_add(types->names, tokens_joined(&types->vocabulary, types->work.arena, &pointee));
    }
}

static enum data_proof read_object(struct c_types *types, struct data_walk *walk, struct text object)
{
    const struct type_tokens tokens = expanded_tokens(types, object);
    enum object_form form = form_of(types, &tokens);
    if (form == FORM_SCALAR) {
        follow_pointer(types, walk, &tokens);
        return DATA_PROVED;
    }
    if (form != FORM_NAMED_RECORD) {
        return DATA_UNREAD;
    }
    unsigned record = names_add(types->names, tokens_joined(&types->vocabulary, types->work.arena, &tokens));
    return c_type_add_members(types, record, &walk->pending) ? DATA_PROVED : DATA_UNREAD;
}

static enum data_proof read_type(struct c_types *types, struct data_walk *walk, unsigned type)
{
    bool array = false;
    struct type_tokens element = c_type_element(types, c_type_written_tokens(types, names_spelling(types->names, type)), &array);
    if (!element.known || element.count == 0) {
        return DATA_UNREAD;
    }
    struct text object = tokens_joined(&types->vocabulary, types->work.arena, &element);
    const struct type_facts *facts = c_type_shape(types, names_add(types->names, object));
    if (facts->shape == SHAPE_FUNCTION) {
        unsigned *slot = list_add(types->work.arena, &walk->functions, sizeof *slot);
        *slot = facts->shape_name;
        return DATA_HOLDS_FUNCTION;
    }
    return read_object(types, walk, object);
}

static struct data_reading finish(const struct data_walk *walk)
{
    struct data_reading reading = {DATA_UNREAD, {NULL, 0, 0}};
    if (walk->pending.count > 0) {
        reading.proof = walk->functions.count > 0 ? DATA_HOLDS_FUNCTION : DATA_PROVED;
        reading.functions = walk->functions;
    }
    return reading;
}

static struct data_reading read_all(struct c_types *types, const struct list *written, bool behind)
{
    struct data_walk walk = {{NULL, 0, 0}, {NULL, 0, 0}, {{NULL, 0, 0}, NULL, 0}, behind};
    c_type_add_all(types, &walk.pending, written);
    for (size_t i = 0; i < walk.pending.count; i++) {
        const unsigned *names = walk.pending.items;
        bool fresh = id_map_add(types->work.arena, &walk.seen, names[i], 0);
        if (fresh && read_type(types, &walk, names[i]) == DATA_UNREAD) {
            const struct data_reading unread = {DATA_UNREAD, {NULL, 0, 0}};
            return unread;
        }
    }
    return finish(&walk);
}

struct data_reading c_type_read_data(struct c_types *types, const struct list *written)
{
    return read_all(types, written, false);
}

const struct data_reading *c_type_read_behind(struct c_types *types, unsigned type)
{
    struct arena *arena = types->work.arena;
    if (id_map_add(arena, &types->behind_index, type, (unsigned)types->behind.count)) {
        const struct list written = {&type, 1, 1};
        const struct data_reading reading = read_all(types, &written, true);
        struct data_reading **slot = list_add(arena, &types->behind, sizeof *slot);
        *slot = arena_allocate(arena, sizeof **slot);
        **slot = reading;
    }
    struct data_reading *const *readings = types->behind.items;
    return readings[*id_map_value(&types->behind_index, type)];
}

struct type_set c_type_member_functions(struct c_types *types, const struct type_member *member)
{
    const struct data_reading reading = c_type_read_data(types, &member->types);
    struct type_set set = type_set_of(types, &reading.functions);
    set.known = reading.proof != DATA_UNREAD;
    return set;
}
