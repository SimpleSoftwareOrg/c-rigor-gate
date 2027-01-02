#include "own_words.h"

#include "library_rules.h"
#include "objects.h"
#include "tree.h"

#include <stdio.h>

enum { WORDS_MAX = 1U << 12 };

/* The declarations that the words use, each one once. */
static uint32_t g_words[WORDS_MAX];
static uint32_t g_word_count;
static bool g_too_many;

static void add_word(uint32_t declaration)
{
    for (uint32_t index = 0U; index < g_word_count; index++) {
        if (g_words[index] == declaration) {
            return;
        }
    }
    if (g_word_count >= (uint32_t)WORDS_MAX) {
        g_too_many = true;
        return;
    }
    g_words[g_word_count++] = declaration;
}

static bool has_value(const tree_node_t *item)
{
    for (uint32_t part = item->first; part != TREE_NONE; part = tree_node(part)->next) {
        if (tree_node(part)->kind >= TREE_BINARY && tree_node(part)->kind <= TREE_LITERAL) {
            return true;
        }
    }
    return false;
}

/* An object whose value the file of the promise decides: nothing outside can write it, or give it its first value. `const int top;` leaves the
 * value to another file. */
static bool decides(const tree_node_t *item)
{
    bool constant = (item->flags & TREE_CONST) != 0U && has_value(item);
    return (item->flags & TREE_STATIC) != 0U || constant;
}

/* The declaration of the same text that says what a name is: a body, or an object with its value. */
static uint32_t find_own(uint32_t declaration)
{
    const tree_node_t *wanted = tree_node(declaration);
    uint32_t unit = tree_unit_of(declaration);
    for (uint32_t node = tree_node(tree_unit(unit)->first)->first; node != TREE_NONE; node = tree_node(node)->next) {
        const tree_node_t *item = tree_node(node);
        bool same = item->kind == wanted->kind && item->name == wanted->name;
        if (same && (item->kind == TREE_FUNCTION ? (item->flags & TREE_BODY) != 0U : decides(item))) {
            return node;
        }
    }
    return TREE_NONE;
}

static bool from_library(uint32_t declaration)
{
    return tree_node(declaration)->kind == TREE_FUNCTION && !tree_in_product(declaration) &&
           library_kind(tree_name(tree_node(declaration)->name)) != LIBRARY_UNKNOWN;
}

static bool stands_outside(uint32_t declaration)
{
    const tree_node_t *item = tree_node(declaration);
    bool object = item->kind == TREE_VARIABLE && (item->flags & (TREE_FILE_SCOPE | TREE_EXTERN)) != 0U;
    return object || item->kind == TREE_FUNCTION;
}

static void read_names(uint32_t declaration, own_words_report_t report)
{
    uint32_t end = tree_end(declaration);
    for (uint32_t node = declaration + 1U; node < end; node++) {
        const tree_node_t *item = tree_node(node);
        if (item->kind != TREE_NAME || item->ref == TREE_NONE || !stands_outside(item->ref) || (tree_node(item->ref)->flags & TREE_MADE) != 0U) {
            continue;
        }
        uint32_t own = find_own(item->ref);
        if (own != TREE_NONE) {
            add_word(own);
        } else if (!from_library(item->ref)) {
            report(node, REFUSE_OWN_WORDS, tree_name(item->name));
        }
    }
}

static void add_roots(const char *name, uint32_t unit_count)
{
    static const char *const parts[] = {"_requires", "_ensures"};
    char word[PROMISE_NAME_MAX + 16U];
    for (uint32_t index = 0U; index < sizeof parts / sizeof parts[0]; index++) {
        (void)snprintf(word, sizeof word, "%s%s", name, parts[index]);
        uint32_t wanted = tree_name_find(word);
        for (uint32_t node = 0U; wanted != TREE_NONE && node < tree_unit_end(unit_count - 1U); node++) {
            const tree_node_t *item = tree_node(node);
            if (item->kind == TREE_FUNCTION && item->name == wanted && (item->flags & TREE_BODY) != 0U) {
                add_word(node);
            }
        }
    }
}

bool own_words_check(char names[][PROMISE_NAME_MAX], uint32_t count, uint32_t unit_count, own_words_report_t report, const char **error)
{
    g_word_count = 0U;
    g_too_many = false;
    for (uint32_t index = 0U; index < count; index++) {
        add_roots(names[index], unit_count);
    }
    for (uint32_t index = 0U; index < g_word_count; index++) {
        read_names(g_words[index], report);
    }
    *error = g_too_many ? "the words of the promises use too many functions and objects" : *error;
    return !g_too_many;
}
