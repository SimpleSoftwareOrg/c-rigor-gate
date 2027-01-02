#include "alignments.h"

#include "source_lex.h"
#include "text_marks.h"
#include "tree.h"

#include <string.h>

static const char g_word[] = "_Alignas";

/* The place of the bracket that closes the one after the word. */
static bool find_brackets(const char *text, size_t length, uint32_t begin, uint32_t *open, uint32_t *close)
{
    src_lex_t lex;
    src_tok_t token;
    uint32_t depth = 0U;
    src_lex_init(&lex, text + begin, length - begin, "");
    bool read = src_lex_next(&lex, &token) && src_lex_tok_equals(&lex, &token, g_word) && src_lex_next(&lex, &token);
    if (!read || !src_lex_tok_equals(&lex, &token, "(")) {
        return false;
    }
    *open = begin + (uint32_t)token.off + 1U;
    do {
        if (src_lex_tok_equals(&lex, &token, "(")) {
            depth++;
        } else if (src_lex_tok_equals(&lex, &token, ")")) {
            depth--;
        }
        *close = begin + (uint32_t)token.off;
    } while (depth > 0U && src_lex_next(&lex, &token) && token.kind != SRC_TOK_EOF);
    return depth == 0U;
}

static bool mark_type(uint32_t node, const char *text, size_t length, const char **error)
{
    uint32_t open = 0U;
    uint32_t close = 0U;
    if (!find_brackets(text, length, tree_node(node)->offset, &open, &close)) {
        *error = "cannot find the type of an _Alignas in the text";
        return false;
    }
    text_change_t before = text_marks_at(node, open, "_Alignof(");
    text_change_t after = text_marks_at(node, close, ")");
    return text_patch_open(&before, error) && text_patch_close(&after, error);
}

static bool stands_at(uint32_t node, const char *text, size_t length)
{
    const tree_node_t *item = tree_node(node);
    return item->kind == TREE_IGNORED && (item->flags & TREE_ALIGNED) != 0U && item->offset + sizeof g_word <= length &&
           memcmp(text + item->offset, g_word, sizeof g_word - 1U) == 0;
}

typedef struct {
    src_lex_t lex;
    src_tok_t token;
    uint32_t depth;
} words_t;

static bool at(const words_t *words, const char *sign)
{
    return src_lex_tok_equals(&words->lex, &words->token, sign);
}

static bool step(words_t *words)
{
    return src_lex_next(&words->lex, &words->token) && words->token.kind != SRC_TOK_EOF;
}

/* From an open bracket to the one that closes it. */
static bool skip_group(words_t *words)
{
    words->depth = 0U;
    do {
        words->depth += at(words, "(") || at(words, "[") ? 1U : 0U;
        words->depth -= at(words, ")") || at(words, "]") ? 1U : 0U;
    } while (words->depth > 0U && step(words));
    return words->depth == 0U;
}

/* The prover leaves out the alignment of a pointer, and of a struct or a union that is defined in the same declaration. */
static bool follows(uint32_t declaration, const char *text)
{
    const tree_node_t *item = tree_node(declaration);
    if (item->name == TREE_NONE) {
        return false;
    }
    words_t words = {.depth = 0U};
    src_lex_init(&words.lex, text + item->offset, item->end - item->offset, "");
    words.lex.headers = true;
    while (step(&words) && !at(&words, "=")) {
        bool alignment = at(&words, g_word);
        if (at(&words, "*") || at(&words, "(") || at(&words, "{") || (alignment && (!step(&words) || !at(&words, "(")))) {
            return false;
        }
        if ((alignment || at(&words, "[")) && !skip_group(&words)) {
            return false;
        }
    }
    return words.lex.error == NULL;
}

/* `_Alignas(long) char left, right;` stands in the tree once for each name, at the same place of the text. */
static bool mark_unit(uint32_t unit, alignments_report_t report, const char **error)
{
    const char *text = NULL;
    size_t length = 0U;
    uint32_t last = TREE_NONE;
    if (!tree_text(unit, &text, &length)) {
        *error = "cannot read the alignments of a text";
        return false;
    }
    for (uint32_t node = tree_unit(unit)->first; node < tree_unit_end(unit); node++) {
        const tree_node_t *item = tree_node(node);
        if (!stands_at(node, text, length)) {
            continue;
        }
        if (last != TREE_NONE && tree_node(last)->parent == item->parent) {
            report(node, REFUSE_TWO_ALIGNMENTS, NULL);
            if (promise_refusal()->active) {
                return true;
            }
        }
        if (!follows(item->parent, text)) {
            report(node, REFUSE_LOST_ALIGNMENT, "");
            if (promise_refusal()->active) {
                return true;
            }
            last = node;
            continue;
        }
        bool again = last != TREE_NONE && tree_node(last)->offset == item->offset;
        last = node;
        if (!again && (item->flags & TREE_BY_TYPE) != 0U && !mark_type(node, text, length, error)) {
            return false;
        }
    }
    return true;
}

bool alignments_mark(alignments_report_t report, const char **error)
{
    for (uint32_t unit = 0U; unit < tree_unit_count(); unit++) {
        if (!mark_unit(unit, report, error)) {
            return false;
        }
    }
    return true;
}
