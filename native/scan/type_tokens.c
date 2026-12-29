#include "type_tokens.h"

#include "pytext.h"
#include "unicode_classes.h"
#include "unicode_normal.h"
#include "utf8.h"

#include <string.h>

enum { ASCII_LAST = 0x7f };

static const char *const word_spellings[TYPE_WORD_COUNT] = {
    [WORD_UNSIGNED] = "unsigned",
    [WORD_SIGNED] = "signed",
    [WORD_SHORT] = "short",
    [WORD_LONG] = "long",
    [WORD_INT] = "int",
    [WORD_CHAR] = "char",
    [WORD_CONST] = "const",
    [WORD_VOLATILE] = "volatile",
    [WORD_RESTRICT] = "restrict",
    [WORD_RESTRICT_PREFIX] = "__restrict",
    [WORD_RESTRICT_BOTH] = "__restrict__",
    [WORD_NONNULL] = "_Nonnull",
    [WORD_NULLABLE] = "_Nullable",
    [WORD_NULLABLE_RESULT] = "_Nullable_result",
    [WORD_NULL_UNSPECIFIED] = "_Null_unspecified",
    [WORD_ATOMIC] = "_Atomic",
    [WORD_VOID] = "void",
    [WORD_FLOAT] = "float",
    [WORD_DOUBLE] = "double",
    [WORD_BOOL] = "_Bool",
    [WORD_COMPLEX] = "_Complex",
    [WORD_STRUCT] = "struct",
    [WORD_UNION] = "union",
    [WORD_ENUM] = "enum",
    [WORD_INT128] = "__int128",
    [WORD_VARIADIC_LIST] = "__builtin_va_list",
};

static const char *const mark_spellings[TYPE_MARK_COUNT] = {
    [MARK_OPEN_PARENTHESIS] = "(", [MARK_CLOSE_PARENTHESIS] = ")", [MARK_OPEN_BRACKET] = "[",
    [MARK_CLOSE_BRACKET] = "]",    [MARK_STAR] = "*",              [MARK_UNNAMED] = "__anon__",
    [MARK_TYPEOF] = "typeof",
    [MARK_TYPEOF_UNQUAL] = "typeof_unqual",
};

void type_vocabulary_open(struct type_vocabulary *vocabulary, struct names *names)
{
    vocabulary->names = names;
    vocabulary->bool_macro = names_add(names, text_of("bool"));
    for (size_t i = 0; i < TYPE_WORD_COUNT; i++) {
        vocabulary->words[i] = names_add(names, text_of(word_spellings[i]));
    }
    for (size_t i = 0; i < TYPE_MARK_COUNT; i++) {
        vocabulary->marks[i] = names_add(names, text_of(mark_spellings[i]));
    }
}

void type_vocabulary_keep_bool(struct type_vocabulary *vocabulary)
{
    vocabulary->bool_macro = NAME_NONE;
}

static bool is_word_between(const struct type_vocabulary *vocabulary, unsigned token, size_t first, size_t end)
{
    for (size_t i = first; i < end; i++) {
        if (vocabulary->words[i] == token) {
            return true;
        }
    }
    return false;
}

bool is_type_word(const struct type_vocabulary *vocabulary, unsigned token)
{
    return is_word_between(vocabulary, token, 0, TYPE_WORD_COUNT);
}

bool is_number_token(const struct type_vocabulary *vocabulary, unsigned token)
{
    struct text spelling = names_spelling(vocabulary->names, token);
    size_t length = 0;
    bool ascii = spelling.length > 0 && spelling.bytes[0] >= '0' && spelling.bytes[0] <= '9';
    return ascii || (spelling.length > 0 && unicode_decimal_digit(utf8_decode(spelling, 0, &length)) >= 0);
}

bool is_mark(const struct type_vocabulary *vocabulary, unsigned token, enum type_mark mark)
{
    return vocabulary->marks[mark] == token;
}

size_t find_mark(const struct type_vocabulary *vocabulary, const struct type_tokens *tokens, enum type_mark mark)
{
    size_t place = 0;
    while (place < tokens->count && !is_mark(vocabulary, tokens->items[place], mark)) {
        place++;
    }
    return place;
}

struct text tokens_joined(const struct type_vocabulary *vocabulary, struct arena *arena, const struct type_tokens *tokens)
{
    struct buffer out;
    buffer_start(&out, arena);
    buffer_add(&out, "", 0);
    for (size_t i = 0; i < tokens->count; i++) {
        buffer_add_string(&out, i == 0 ? "" : " ");
        buffer_add_text(&out, names_spelling(vocabulary->names, tokens->items[i]));
    }
    return buffer_text(&out);
}

static size_t unnamed_end(struct text type, size_t start)
{
    struct text rest = text_from(type, start + 1);
    if (!text_starts_with(rest, text_of("unnamed")) && !text_starts_with(rest, text_of("anonymous"))) {
        return 0;
    }
    size_t end = start + 1;
    while (end < type.length && type.bytes[end] != '(' && type.bytes[end] != ')') {
        end++;
    }
    return end < type.length && type.bytes[end] == ')' ? end + 1 : 0;
}

static size_t attribute_body_end(struct text type, size_t offset)
{
    size_t depth = 0;
    for (; offset < type.length && depth <= 2; offset++) {
        if (type.bytes[offset] == ')' && depth == 0) {
            return offset + 1 < type.length && type.bytes[offset + 1] == ')' ? offset + 2 : 0;
        }
        depth += type.bytes[offset] == '(' ? 1 : 0;
        depth -= type.bytes[offset] == ')' ? 1 : 0;
    }
    return 0;
}

static size_t attribute_end(struct text type, size_t start)
{
    static const char word[] = "__attribute__";
    size_t offset = start + sizeof word - 1;
    size_t length = 0;
    while (offset < type.length && unicode_is_space(utf8_decode(type, offset, &length))) {
        offset += length;
    }
    return text_starts_with(text_from(type, offset), text_of("((")) ? attribute_body_end(type, offset + 2) : 0;
}

struct type_cut {
    const char *start;
    const char *replacement;
    size_t (*end)(struct text type, size_t start);
};

static struct text cut(struct arena *arena, struct text type, const struct type_cut *rule)
{
    struct text wanted = text_of(rule->start);
    size_t found = text_find(type, wanted, 0);
    size_t kept = 0;
    struct buffer out;
    if (found >= type.length) {
        return type;
    }
    buffer_start(&out, arena);
    while (found < type.length) {
        size_t end = rule->end(type, found);
        if (end > 0) {
            buffer_add_text(&out, text_slice(type, kept, found));
            buffer_add_string(&out, rule->replacement);
            kept = end;
        }
        found = text_find(type, wanted, end > 0 ? end : found + 1);
    }
    buffer_add_text(&out, text_from(type, kept));
    return buffer_text(&out);
}

struct text type_without_unnamed(struct arena *arena, struct text type)
{
    static const struct type_cut rule = {"(", " __anon__ ", unnamed_end};
    return cut(arena, type, &rule);
}

struct text type_without_attributes(struct arena *arena, struct text type)
{
    static const struct type_cut rule = {"__attribute__", " ", attribute_end};
    return cut(arena, type, &rule);
}

static bool continues_word(char byte, bool digits_only)
{
    char lower = (char)(byte | 0x20);
    bool digit = byte >= '0' && byte <= '9';
    return digit || (!digits_only && ((lower >= 'a' && lower <= 'z') || byte == '_'));
}

static size_t token_length(struct text type, size_t offset)
{
    bool digits = type.bytes[offset] >= '0' && type.bytes[offset] <= '9';
    size_t length = 0;
    if (!continues_word(type.bytes[offset], false)) {
        utf8_decode(type, offset, &length);
        return text_starts_with(text_from(type, offset), text_of("...")) ? 3 : length;
    }
    while (offset + length < type.length && continues_word(type.bytes[offset + length], digits)) {
        length++;
    }
    return length;
}

static bool is_unread_letter(struct text type, size_t offset, unsigned long code_point)
{
    bool number = unicode_decimal_digit(code_point) >= 0 && (offset == 0 || !continues_word(type.bytes[offset - 1], false));
    return (code_point > ASCII_LAST && !number) || code_point == '$' || code_point == '\\';
}

static bool is_tag_word(const struct type_vocabulary *vocabulary, unsigned token)
{
    return is_word_between(vocabulary, token, WORD_STRUCT, WORD_INT128);
}

static unsigned plain_spelling(const struct type_vocabulary *vocabulary, const struct type_tokens *before, unsigned token)
{
    bool tag = before->count > 0 && is_tag_word(vocabulary, before->items[before->count - 1]);
    return token == vocabulary->bool_macro && !tag ? vocabulary->words[WORD_BOOL] : token;
}

static size_t bool_end(struct text type, size_t start)
{
    size_t end = start + sizeof "bool" - 1;
    bool inside = (start > 0 && continues_word(type.bytes[start - 1], false)) || (end < type.length && continues_word(type.bytes[end], false));
    return inside ? 0 : end;
}

struct text type_with_one_bool(const struct type_vocabulary *vocabulary, struct arena *arena, struct text type)
{
    static const struct type_cut rule = {"bool", "_Bool", bool_end};
    return vocabulary->bool_macro == NAME_NONE ? type : cut(arena, type, &rule);
}

struct type_tokens type_split(const struct type_vocabulary *vocabulary, struct arena *arena, struct text type)
{
    struct type_tokens tokens = {arena_allocate(arena, type.length * sizeof(unsigned)), 0, true};
    size_t length = 0;
    for (size_t offset = 0; offset < type.length; offset += length) {
        unsigned long code_point = utf8_decode(type, offset, &length);
        if (unicode_is_space(code_point)) {
            continue;
        }
        tokens.known = tokens.known && !is_unread_letter(type, offset, code_point);
        length = token_length(type, offset);
        unsigned token = names_add(vocabulary->names, text_slice(type, offset, offset + length));
        if (!is_word_between(vocabulary, token, INTEGER_WORD_COUNT, WORD_VOID)) {
            tokens.items[tokens.count] = plain_spelling(vocabulary, &tokens, token);
            tokens.count++;
        }
    }
    return tokens;
}

static unsigned integer_token(const struct type_vocabulary *vocabulary, const size_t *seen)
{
    static const char *const spellings[][2] = {
        {"char", "unsigned_char"}, {"signed_char", "unsigned_char"}, {"short", "unsigned_short"},
        {"int", "unsigned_int"},   {"long", "unsigned_long"},        {"long_long", "unsigned_long_long"},
    };
    enum { PLAIN_CHAR, SIGNED_CHAR, SHORT, INT, LONG, LONG_LONG };
    unsigned base = seen[WORD_LONG] >= 2 ? LONG_LONG : seen[WORD_LONG] == 1 ? LONG : INT;
    base = seen[WORD_SHORT] > 0 ? SHORT : base;
    if (seen[WORD_CHAR] > 0) {
        base = seen[WORD_SIGNED] > 0 ? SIGNED_CHAR : PLAIN_CHAR;
    }
    return names_add(vocabulary->names, text_of(spellings[base][seen[WORD_UNSIGNED] > 0 ? 1 : 0]));
}

static size_t integer_run(const struct type_vocabulary *vocabulary, const struct type_tokens *tokens, size_t start, size_t *seen)
{
    size_t place = start;
    memset(seen, 0, INTEGER_WORD_COUNT * sizeof *seen);
    while (place < tokens->count && is_word_between(vocabulary, tokens->items[place], 0, INTEGER_WORD_COUNT)) {
        for (size_t i = 0; i < INTEGER_WORD_COUNT; i++) {
            seen[i] += vocabulary->words[i] == tokens->items[place] ? 1 : 0;
        }
        place++;
    }
    return place;
}

bool starts_alphabetic(struct text spelling)
{
    size_t length = 0;
    return spelling.length > 0 && unicode_is_alphabetic(utf8_decode(spelling, 0, &length));
}

struct unified {
    const struct type_vocabulary *vocabulary;
    struct type_tokens tokens;
    bool tag;
};

static void add_unified(struct unified *out, unsigned token)
{
    unsigned enum_word = out->vocabulary->words[WORD_ENUM];
    bool after_enum = out->tag && out->tokens.items[out->tokens.count - 1] == enum_word;
    bool dropped = after_enum && starts_alphabetic(names_spelling(out->vocabulary->names, token));
    out->tag = !dropped && token == enum_word;
    if (!dropped) {
        out->tokens.items[out->tokens.count++] = token;
    }
}

struct type_tokens type_unify(const struct type_vocabulary *vocabulary, struct arena *arena, const struct type_tokens *tokens)
{
    struct unified out = {vocabulary, {arena_allocate(arena, (tokens->count + 1) * sizeof(unsigned)), 0, true}, false};
    size_t seen[INTEGER_WORD_COUNT];
    size_t place = 0;
    while (place < tokens->count) {
        size_t after = integer_run(vocabulary, tokens, place, seen);
        if (after > place) {
            out.tokens.items[out.tokens.count++] = integer_token(vocabulary, seen);
            place = after;
        } else {
            add_unified(&out, tokens->items[place++]);
        }
    }
    return out.tokens;
}
