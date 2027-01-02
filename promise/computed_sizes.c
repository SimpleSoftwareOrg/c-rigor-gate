#include "computed_sizes.h"

#include "offset_values.h"
#include "refusal.h"
#include "source_lex.h"
#include "tree.h"

#include <stdlib.h>
#include <string.h>

enum { NAMES_MAX = 4096, PLACES_MAX = 1U << 19 };

/* What may follow after `enum`, `struct` or `union`: a tag, the attributes, and the list of its parts. */
typedef enum { BEGINS_NOTHING, BEGINS_TAG, BEGINS_LIST, BEGINS_ATTRIBUTE } begin_t;

typedef struct {
    src_lex_t lex;
    src_tok_t token;
    src_tok_t before;
    uint32_t brackets;
    uint32_t aligned;
    uint32_t listed;
    uint32_t rounds;
    uint32_t begin;
    begin_t begins;
    bool counted;
} reader_t;

/* The places of the floating numbers, the enums and the structs that the tree of one unit holds. */
static uint32_t g_places[PLACES_MAX];
static uint32_t g_place_count;

static uint32_t g_names[NAMES_MAX];
static uint32_t g_name_count;

/* Every typedef of the unit that leads to an enum or to a floating number. */
static bool collect_names(uint32_t unit)
{
    g_name_count = 0U;
    for (uint32_t node = tree_unit(unit)->first; node < tree_unit_end(unit); node++) {
        const tree_node_t *item = tree_node(node);
        if ((item->flags & TREE_TYPEDEF) == 0U || (item->type != TYPE_ENUM && item->type != TYPE_FLOATING && item->type != TYPE_UNKNOWN)) {
            continue;
        }
        if (item->type == TYPE_UNKNOWN && item->ref != TREE_NONE && tree_node(item->ref)->kind == TREE_RECORD) {
            continue;
        }
        if (g_name_count >= (uint32_t)NAMES_MAX) {
            return false;
        }
        g_names[g_name_count++] = node;
    }
    return true;
}

static bool sign(const reader_t *reader, const char *word)
{
    return src_lex_tok_equals(&reader->lex, &reader->token, word);
}

/* A name with two meanings counts as the worse one. */
static bool names_type(const reader_t *reader, uint8_t type)
{
    for (uint32_t idx = 0U; reader->token.kind == SRC_TOK_IDENT && idx < g_name_count; idx++) {
        const tree_node_t *item = tree_node(g_names[idx]);
        if (item->type == type && sign(reader, tree_name(item->name))) {
            return true;
        }
    }
    return false;
}

static uint32_t count_sign(const reader_t *reader, uint32_t depth, const char *open, const char *close)
{
    if (sign(reader, open)) {
        return depth + 1U;
    }
    return depth > 0U && sign(reader, close) ? depth - 1U : depth;
}

static bool is_floating(const reader_t *reader);

/* `aligned` counts the round brackets from the one after `_Alignas` on, `listed` the braces from the one of an enum on. */
static void read_sign(reader_t *reader)
{
    bool begins = reader->before.kind == SRC_TOK_IDENT && src_lex_tok_equals(&reader->lex, &reader->before, "_Alignas");
    reader->brackets = count_sign(reader, reader->brackets, "[", "]");
    if (begins || reader->aligned > 0U) {
        reader->aligned = count_sign(reader, reader->aligned, "(", ")");
    }
    if ((reader->counted && reader->begins != BEGINS_NOTHING) || reader->listed > 0U) {
        reader->listed = count_sign(reader, reader->listed, "{", "}");
    }
}

/* `enum {`, `struct pair {` and `struct __attribute__((unused)) pair {`. */
static void expect_list(reader_t *reader)
{
    if (sign(reader, "enum") || sign(reader, "struct") || sign(reader, "union")) {
        reader->begins = BEGINS_TAG;
        reader->begin = (uint32_t)reader->token.off;
        reader->counted = sign(reader, "enum");
    } else if (reader->begins != BEGINS_NOTHING && (sign(reader, "__attribute__") || sign(reader, "__attribute"))) {
        reader->rounds = 0U;
        reader->begins = BEGINS_ATTRIBUTE;
    } else if (reader->begins == BEGINS_ATTRIBUTE) {
        reader->rounds = count_sign(reader, reader->rounds, "(", ")");
        reader->begins = reader->rounds == 0U ? BEGINS_TAG : BEGINS_ATTRIBUTE;
    } else {
        reader->begins = reader->begins == BEGINS_TAG && reader->token.kind == SRC_TOK_IDENT ? BEGINS_LIST : BEGINS_NOTHING;
    }
}

static int by_place(const void *left, const void *right)
{
    uint32_t one = *(const uint32_t *)left;
    uint32_t two = *(const uint32_t *)right;
    return one < two ? -1 : one > two ? 1 : 0;
}

static bool has_place(const tree_node_t *item)
{
    const char *word = tree_name(item->word);
    bool wanted = strcmp(word, "FloatingLiteral") == 0 || strcmp(word, "EnumDecl") == 0 || strcmp(word, "RecordDecl") == 0;
    return wanted && (item->flags & TREE_NOWHERE) == 0U;
}

static bool collect_places(uint32_t unit)
{
    g_place_count = 0U;
    for (uint32_t node = tree_unit(unit)->first; node < tree_unit_end(unit); node++) {
        if (!has_place(tree_node(node))) {
            continue;
        }
        if (g_place_count >= (uint32_t)PLACES_MAX) {
            return false;
        }
        g_places[g_place_count++] = tree_node(node)->offset;
    }
    qsort(g_places, g_place_count, sizeof g_places[0], by_place);
    return true;
}

static bool in_tree(uint32_t offset)
{
    return bsearch(&offset, g_places, g_place_count, sizeof g_places[0], by_place) != NULL;
}

static bool hidden_number(const reader_t *reader)
{
    return reader->token.kind == SRC_TOK_NUMBER && is_floating(reader) && !in_tree((uint32_t)reader->token.off);
}

/* `(struct { int left; } *)word`: the tree does not say what a type inside of an expression is, nor one of a parameter. */
static bool hidden_list(const reader_t *reader)
{
    return reader->begins != BEGINS_NOTHING && reader->begins != BEGINS_ATTRIBUTE && sign(reader, "{") && !in_tree(reader->begin);
}

/* `1e3`, `1.5`, `0x1p3`, and the names of the floating types. */
static bool is_floating(const reader_t *reader)
{
    static const char *const names[] = {"float", "double", "_Complex", "_Float16", "_Float128", "float_t", "double_t"};
    for (size_t idx = 0U; idx < sizeof names / sizeof names[0]; idx++) {
        if (sign(reader, names[idx])) {
            return true;
        }
    }
    if (names_type(reader, TYPE_FLOATING)) {
        return true;
    }
    const char *text = reader->lex.text + reader->token.off;
    bool hex = reader->token.len > 1U && text[0] == '0' && (text[1] == 'x' || text[1] == 'X');
    for (size_t at = 0U; reader->token.kind == SRC_TOK_NUMBER && at < reader->token.len; at++) {
        bool power = hex ? text[at] == 'p' || text[at] == 'P' : text[at] == 'e' || text[at] == 'E';
        if (power || text[at] == '.') {
            return true;
        }
    }
    return false;
}

static void judge_size(const reader_t *reader, uint32_t unit, computed_sizes_report_t report)
{
    uint32_t offset = (uint32_t)reader->token.off;
    if (sign(reader, "__builtin_offsetof") && !offset_values_known(unit, offset)) {
        report(unit, offset, REFUSE_OTHER_KIND, "offsetof");
    } else if (is_floating(reader)) {
        report(unit, offset, REFUSE_OTHER_TYPE, "a floating number in the size of an array or in an alignment");
    } else if (sign(reader, "enum") || names_type(reader, TYPE_ENUM)) {
        report(unit, offset, REFUSE_ENUM, NULL);
    } else if (names_type(reader, TYPE_UNKNOWN)) {
        report(unit, offset, REFUSE_STRANGE_TYPE, NULL);
    }
}

static void judge_token(const reader_t *reader, uint32_t unit, computed_sizes_report_t report)
{
    uint32_t offset = (uint32_t)reader->token.off;
    if (hidden_list(reader)) {
        report(unit, offset, REFUSE_OTHER_KIND, "a struct, a union or an enum with its parts inside of an expression or a parameter");
    } else if (hidden_number(reader) || (reader->listed > 0U && is_floating(reader))) {
        report(unit, offset, REFUSE_OTHER_TYPE, "a floating number in a constant");
    } else if (reader->brackets > 0U || reader->aligned > 0U) {
        judge_size(reader, unit, report);
    }
}

static bool begin_unit(reader_t *reader, uint32_t unit)
{
    const char *text = NULL;
    size_t length = 0U;
    memset(reader, 0, sizeof *reader);
    bool begun = collect_names(unit) && collect_places(unit) && tree_text(unit, &text, &length);
    src_lex_init(&reader->lex, text, length, tree_unit(unit)->shown_path);
    return begun;
}

static bool check_unit(uint32_t unit, computed_sizes_report_t report, const char **error)
{
    static reader_t reader;
    if (!begin_unit(&reader, unit)) {
        *error = "cannot read the sizes of the arrays";
        return false;
    }
    while (src_lex_next(&reader.lex, &reader.token) && reader.token.kind != SRC_TOK_EOF) {
        if (reader.token.kind == SRC_TOK_PUNCT) {
            read_sign(&reader);
        }
        judge_token(&reader, unit, report);
        if (promise_refusal()->active) {
            return true;
        }
        expect_list(&reader);
        reader.before = reader.token;
    }
    *error = reader.lex.error;
    return reader.lex.error == NULL;
}

bool computed_sizes_check(computed_sizes_report_t report, const char **error)
{
    for (uint32_t unit = 0U; unit < tree_unit_count(); unit++) {
        if (!check_unit(unit, report, error)) {
            return false;
        }
    }
    return true;
}
