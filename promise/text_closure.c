#include "text_closure.h"

#include "hash.h"
#include "objects.h"
#include "source_lex.h"
#include "tree.h"

#include <string.h>

enum { CHUNKS_MAX = 4096 };

typedef struct {
    const text_closure_t *closure;
    const char *text;
    size_t length;
    uint32_t chunks[CHUNKS_MAX];
    uint32_t count;
    const char *error;
} search_t;

static char g_joined[PROMISE_INPUT_LIMIT_BYTES];
static size_t g_joined_length;
static search_t g_search;

/* The promised function itself, and the parts of a promise that a comparison judges by their meaning. */
static bool skipped(const text_closure_t *closure, const char *name)
{
    static const char *const parts[] = {"", "_given", "_got", "_requires", "_ensures"};
    for (uint32_t idx = 0U; idx < closure->skipped_count; idx++) {
        size_t length = strlen(closure->skipped[idx]);
        for (size_t part = 0U; part < sizeof parts / sizeof parts[0]; part++) {
            if (strncmp(closure->skipped[idx], name, length) == 0 && strcmp(name + length, parts[part]) == 0) {
                return true;
            }
        }
    }
    return false;
}

/* A tag, a typedef or an enum constant inside the declaration, at any depth: C sees them from outside too. */
static bool holds_name(uint32_t node, uint32_t name)
{
    uint32_t end = tree_end(node);
    for (uint32_t inner = node; inner < end; inner++) {
        const tree_node_t *item = tree_node(inner);
        bool record = item->kind == TREE_RECORD && item->first != TREE_NONE;
        if ((record || item->kind == TREE_TYPE_NAME) && item->name == name) {
            return true;
        }
    }
    return false;
}

/* A declaration of the user that gives `name` its meaning. The promised function itself is not among them. */
static bool defines(uint32_t node, uint32_t name)
{
    const tree_node_t *item = tree_node(node);
    if ((item->flags & TREE_USER) == 0U) {
        return false;
    }
    bool object = item->kind == TREE_FUNCTION || item->kind == TREE_VARIABLE;
    return (object && item->name == name) || (item->kind != TREE_FUNCTION && holds_name(node, name));
}

static void add_chunk(search_t *search, uint32_t node)
{
    for (uint32_t idx = 0U; idx < search->count; idx++) {
        if (search->chunks[idx] == node) {
            return;
        }
    }
    if (search->count >= (uint32_t)CHUNKS_MAX) {
        search->error = "a function of the promise uses too many definitions";
        return;
    }
    search->chunks[search->count++] = node;
}

static void add_name(search_t *search, uint32_t wanted)
{
    if (wanted == TREE_NONE || skipped(search->closure, tree_name(wanted))) {
        return;
    }
    uint32_t top = tree_node(tree_unit(search->closure->unit)->first)->first;
    for (uint32_t node = top; node != TREE_NONE; node = tree_node(node)->next) {
        if (defines(node, wanted)) {
            add_chunk(search, node);
        }
    }
}

/* From the end of the declaration before to the begin of the one after: `typedef struct { ... } pair_t` is one declaration. */
static bool find_chunk(const search_t *search, uint32_t node, size_t *begin, size_t *end)
{
    const tree_node_t *own = tree_node(node);
    uint32_t top = tree_node(tree_unit(search->closure->unit)->first)->first;
    *begin = 0U;
    *end = search->length;
    for (uint32_t other = top; other != TREE_NONE; other = tree_node(other)->next) {
        const tree_node_t *item = tree_node(other);
        if ((item->flags & TREE_USER) == 0U) {
            continue;
        }
        *begin = item->end <= own->offset && item->end > *begin ? item->end : *begin;
        *end = item->offset >= own->end && item->offset < *end ? item->offset : *end;
    }
    return own->end > own->offset;
}

static bool append(search_t *search, const char *text, size_t length)
{
    if (g_joined_length + length + 1U > sizeof g_joined) {
        search->error = "a function of the promise uses too much text";
        return false;
    }
    memcpy(g_joined + g_joined_length, text, length);
    g_joined_length += length;
    g_joined[g_joined_length++] = '\n';
    return true;
}

static void follow_name(search_t *search, const src_tok_t *token)
{
    if (token->kind == SRC_TOK_IDENT) {
        add_name(search, tree_name_find_part(search->text + token->off, token->len));
    }
}

static bool read_chunk(search_t *search, uint32_t node)
{
    size_t begin = 0U;
    size_t end = 0U;
    if (!find_chunk(search, node, &begin, &end)) {
        search->error = "a definition of the promise has no place in its text";
        return false;
    }
    src_lex_t lex;
    src_tok_t token;
    src_lex_init(&lex, search->text, search->length, "promise");
    while (src_lex_next(&lex, &token)) {
        if (token.kind == SRC_TOK_EOF || token.off >= end) {
            return true;
        }
        if (token.off < begin || token.kind == SRC_TOK_DIRECTIVE) {
            continue;
        }
        if (!append(search, search->text + token.off, token.len)) {
            return false;
        }
        follow_name(search, &token);
    }
    search->error = lex.error != NULL ? lex.error : "cannot read the text of a promise again";
    return false;
}

bool text_closure_digest(const text_closure_t *closure, char digest[65], const char **error)
{
    memset(&g_search, 0, sizeof g_search);
    g_search.closure = closure;
    g_joined_length = 0U;
    if (!tree_text(closure->unit, &g_search.text, &g_search.length)) {
        *error = "cannot read the text of a promise again";
        return false;
    }
    add_name(&g_search, tree_name_find(closure->function));
    for (uint32_t idx = 0U; idx < g_search.count && g_search.error == NULL; idx++) {
        if (!read_chunk(&g_search, g_search.chunks[idx])) {
            break;
        }
    }
    *error = g_search.error;
    promise_sha256_hex((const unsigned char *)g_joined, g_joined_length, digest);
    return g_search.error == NULL;
}
