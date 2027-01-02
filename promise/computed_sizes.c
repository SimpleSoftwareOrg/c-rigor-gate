#include "computed_sizes.h"

#include "offset_values.h"
#include "refusal.h"
#include "source_lex.h"
#include "tree.h"

#include <string.h>

enum { NAMES_MAX = 4096 };

typedef struct {
    src_lex_t lex;
    src_tok_t token;
    src_tok_t before;
    uint32_t brackets;
    uint32_t aligned;
} reader_t;

static uint32_t g_enums[NAMES_MAX];
static uint32_t g_enum_count;

/* Every typedef of the unit that leads to an enum. */
static bool collect_enums(uint32_t unit)
{
    g_enum_count = 0U;
    for (uint32_t node = tree_unit(unit)->first; node < tree_unit_end(unit); node++) {
        const tree_node_t *item = tree_node(node);
        if ((item->flags & TREE_TYPEDEF) == 0U || (item->type != TYPE_ENUM && item->type != TYPE_UNKNOWN)) {
            continue;
        }
        if (item->type == TYPE_UNKNOWN && item->ref != TREE_NONE && tree_node(item->ref)->kind == TREE_RECORD) {
            continue;
        }
        if (g_enum_count >= (uint32_t)NAMES_MAX) {
            return false;
        }
        g_enums[g_enum_count++] = node;
    }
    return true;
}

static bool names_enum(const reader_t *reader, bool *known)
{
    *known = true;
    if (src_lex_tok_equals(&reader->lex, &reader->token, "enum")) {
        return true;
    }
    for (uint32_t idx = 0U; idx < g_enum_count; idx++) {
        if (src_lex_tok_equals(&reader->lex, &reader->token, tree_name(tree_node(g_enums[idx])->name))) {
            *known = tree_node(g_enums[idx])->type == TYPE_ENUM;
            return true;
        }
    }
    return false;
}

static uint32_t count_sign(const reader_t *reader, uint32_t depth, const char *open, const char *close)
{
    if (src_lex_tok_equals(&reader->lex, &reader->token, open)) {
        return depth + 1U;
    }
    return depth > 0U && src_lex_tok_equals(&reader->lex, &reader->token, close) ? depth - 1U : depth;
}

/* `aligned` counts the round brackets from the one after `_Alignas` on. */
static void read_sign(reader_t *reader)
{
    bool begins = reader->before.kind == SRC_TOK_IDENT && src_lex_tok_equals(&reader->lex, &reader->before, "_Alignas");
    reader->brackets = count_sign(reader, reader->brackets, "[", "]");
    if (begins || reader->aligned > 0U) {
        reader->aligned = count_sign(reader, reader->aligned, "(", ")");
    }
}

/* `1e3`, `1.5`, `0x1p3`, and the names of the floating types. */
static bool is_floating(const reader_t *reader)
{
    static const char *const names[] = {"float", "double", "_Complex", "_Float16", "_Float128", "float_t", "double_t"};
    for (size_t idx = 0U; idx < sizeof names / sizeof names[0]; idx++) {
        if (src_lex_tok_equals(&reader->lex, &reader->token, names[idx])) {
            return true;
        }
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

static void judge_token(const reader_t *reader, uint32_t unit, computed_sizes_report_t report)
{
    bool known = true;
    uint32_t offset = (uint32_t)reader->token.off;
    if (reader->brackets == 0U && reader->aligned == 0U) {
        return;
    }
    if (src_lex_tok_equals(&reader->lex, &reader->token, "__builtin_offsetof") && !offset_values_known(unit, offset)) {
        report(unit, offset, REFUSE_OTHER_KIND, "offsetof");
    } else if (is_floating(reader)) {
        report(unit, offset, REFUSE_OTHER_TYPE, "a floating number in the size of an array or in an alignment");
    } else if (reader->token.kind == SRC_TOK_IDENT && names_enum(reader, &known)) {
        report(unit, offset, known ? REFUSE_ENUM : REFUSE_STRANGE_TYPE, NULL);
    }
}

static bool check_unit(uint32_t unit, computed_sizes_report_t report, const char **error)
{
    static reader_t reader;
    const char *text = NULL;
    size_t length = 0U;
    memset(&reader, 0, sizeof reader);
    if (!collect_enums(unit) || !tree_text(unit, &text, &length)) {
        *error = "cannot read the sizes of the arrays";
        return false;
    }
    src_lex_init(&reader.lex, text, length, tree_unit(unit)->shown_path);
    while (src_lex_next(&reader.lex, &reader.token) && reader.token.kind != SRC_TOK_EOF) {
        if (reader.token.kind == SRC_TOK_PUNCT) {
            read_sign(&reader);
        }
        judge_token(&reader, unit, report);
        if (promise_refusal()->active) {
            return true;
        }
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
