#include "text_closure.h"

#include "every_word.h"
#include "hash.h"
#include "objects.h"
#include "source_lex.h"
#include "text_patch.h"
#include "tree.h"

#include <string.h>

enum { WORDS_MAX = 1U << 20, PIECES_MAX = 1U << 16, MEANINGS_MAX = 1U << 18, MEANING_SLOTS = 1U << 19, CHUNKS_MAX = 4096 };

typedef struct {
    uint32_t offset;
    uint32_t length;
    uint32_t name;
    bool directive;
} word_t;

/* One declaration at the top of the text. `begin` and `end` are words: from the end of the declaration before to the begin of the one after,
 * because `typedef struct { ... } pair_t` is two nodes and one declaration. */
typedef struct {
    uint32_t node;
    uint32_t begin;
    uint32_t end;
    uint32_t round;
    uint32_t typed;
    bool settled;
} piece_t;

/* A piece that gives `name` a meaning, in the order of the text. */
typedef struct {
    uint32_t name;
    uint32_t piece;
    uint32_t next;
} meaning_t;

typedef struct {
    const text_closure_t *closure;
    uint32_t chunks[CHUNKS_MAX];
    uint32_t count;
    bool open;
    const char *error;
} search_t;

static word_t g_words[WORDS_MAX];
static uint32_t g_word_count;
static piece_t g_pieces[PIECES_MAX];
static uint32_t g_piece_count;
static meaning_t g_meanings[MEANINGS_MAX];
static uint32_t g_meaning_count;
static uint32_t g_first[MEANING_SLOTS];
static uint32_t g_last[MEANING_SLOTS];
static uint32_t g_round;
static uint32_t g_unit;
static const char *g_text;
static char g_joined[PROMISE_INPUT_LIMIT_BYTES];
static size_t g_joined_length;
static search_t g_search;
static uint32_t g_types[CHUNKS_MAX];

static word_t word_of(const src_tok_t *token)
{
    uint32_t name = token->kind == SRC_TOK_IDENT ? tree_name_find_part(g_text + token->off, token->len) : TREE_NONE;
    return (word_t){(uint32_t)token->off, (uint32_t)token->len, name, token->kind == SRC_TOK_DIRECTIVE};
}

static bool read_words(const char **error)
{
    size_t length = 0U;
    src_lex_t lex;
    src_tok_t token;
    if (!tree_text(g_unit, &g_text, &length)) {
        *error = "cannot read the text of a promise again";
        return false;
    }
    src_lex_init(&lex, g_text, length, "promise");
    lex.headers = true;
    for (g_word_count = 0U; src_lex_next(&lex, &token); g_word_count++) {
        if (token.kind == SRC_TOK_EOF) {
            return true;
        }
        if (g_word_count >= (uint32_t)WORDS_MAX) {
            *error = "the text of a promise has too many words";
            return false;
        }
        g_words[g_word_count] = word_of(&token);
    }
    *error = lex.error != NULL ? lex.error : "cannot read the text of a promise again";
    return false;
}

/* The first word at or after a place of the text. */
static uint32_t word_at(uint32_t offset)
{
    uint32_t low = 0U;
    uint32_t high = g_word_count;
    while (low < high) {
        uint32_t middle = low + (high - low) / 2U;
        if (g_words[middle].offset < offset) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    return low;
}

static uint32_t slot_of(uint32_t name)
{
    return name * 2654435761U % (uint32_t)MEANING_SLOTS;
}

static bool add_meaning(uint32_t name, uint32_t piece, const char **error)
{
    uint32_t slot = slot_of(name);
    if (name == TREE_NONE) {
        return true;
    }
    if (g_meaning_count >= (uint32_t)MEANINGS_MAX) {
        *error = "the text of a promise declares too many names";
        return false;
    }
    meaning_t meaning = {name, piece, TREE_NONE};
    g_meanings[g_meaning_count] = meaning;
    if (g_last[slot] == TREE_NONE) {
        g_first[slot] = g_meaning_count;
    } else {
        g_meanings[g_last[slot]].next = g_meaning_count;
    }
    g_last[slot] = g_meaning_count++;
    return true;
}

/* The name of an object or a function, and each tag, typedef and enum constant at any depth: C sees them from outside too. */
static bool add_names(uint32_t piece, const char **error)
{
    uint32_t node = g_pieces[piece].node;
    const tree_node_t *own = tree_node(node);
    if ((own->kind == TREE_FUNCTION || own->kind == TREE_VARIABLE) && !add_meaning(own->name, piece, error)) {
        return false;
    }
    uint32_t end = own->kind == TREE_FUNCTION ? node : tree_end(node);
    for (uint32_t inner = node; inner < end; inner++) {
        const tree_node_t *item = tree_node(inner);
        if ((item->kind == TREE_RECORD || item->kind == TREE_TYPE_NAME) && !add_meaning(item->name, piece, error)) {
            return false;
        }
    }
    return true;
}

/* What the compiler declares itself has no place in the text, and it is the same for every text. */
static bool read_pieces(const char **error)
{
    g_piece_count = 0U;
    g_meaning_count = 0U;
    memset(g_first, 0xff, sizeof g_first);
    memset(g_last, 0xff, sizeof g_last);
    for (uint32_t node = tree_node(tree_unit(g_unit)->first)->first; node != TREE_NONE; node = tree_node(node)->next) {
        if ((tree_node(node)->flags & TREE_NOWHERE) != 0U) {
            continue;
        }
        if (g_piece_count >= (uint32_t)PIECES_MAX) {
            *error = "the text of a promise has too many declarations";
            return false;
        }
        piece_t piece = {node, 0U, 0U, 0U, 0U, false};
        g_pieces[g_piece_count] = piece;
        if (!add_names(g_piece_count++, error)) {
            return false;
        }
    }
    return true;
}

bool text_closure_begin(uint32_t unit, const char **error)
{
    g_unit = unit;
    g_round = 0U;
    return read_words(error) && read_pieces(error);
}

static void find_words(piece_t *piece)
{
    const tree_node_t *own = tree_node(piece->node);
    uint32_t begin = 0U;
    uint32_t end = UINT32_MAX;
    for (uint32_t idx = 0U; idx < g_piece_count; idx++) {
        const tree_node_t *other = tree_node(g_pieces[idx].node);
        begin = other->end <= own->offset && other->end > begin ? other->end : begin;
        end = other->offset >= own->end && other->offset < end ? other->offset : end;
    }
    piece->begin = word_at(begin);
    piece->end = end == UINT32_MAX ? g_word_count : word_at(end);
}

static void settle_words(piece_t *piece)
{
    if (!piece->settled) {
        find_words(piece);
        piece->settled = true;
    }
}

/* Static data that may change, also inside a function, or a place that has another text for the prover. */
static bool holds_open_value(uint32_t node)
{
    const tree_node_t *own = tree_node(node);
    uint32_t end = tree_end(node);
    for (uint32_t inner = node; inner < end; inner++) {
        const tree_node_t *item = tree_node(inner);
        bool lasts = inner == node || (item->flags & (TREE_STATIC | TREE_EXTERN)) != 0U;
        if (item->kind == TREE_VARIABLE && lasts && (item->flags & TREE_CONST) == 0U) {
            return true;
        }
    }
    return text_patch_between(g_unit, own->offset, own->end);
}

static void add_chunk(search_t *search, uint32_t index)
{
    piece_t *piece = &g_pieces[index];
    if (piece->round == g_round) {
        return;
    }
    if (search->count >= (uint32_t)CHUNKS_MAX) {
        search->error = "a function of the promise uses too many definitions";
        return;
    }
    settle_words(piece);
    piece->round = g_round;
    search->open = search->open || holds_open_value(piece->node);
    search->chunks[search->count++] = index;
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

/* The two structs of the promise: every_word.h refuses a text that uses these names for anything else. */
static bool is_judged(const char *judged, uint32_t name)
{
    const char *word = tree_name(name);
    return judged != NULL && every_word_is_struct_of(judged, word, strlen(word));
}

static bool is_promised(const text_closure_t *closure, uint32_t name)
{
    for (uint32_t idx = 0U; idx < closure->skipped_count; idx++) {
        if (strcmp(closure->skipped[idx], tree_name(name)) == 0) {
            return true;
        }
    }
    return false;
}

/* A declaration says something else to a word that stands before it than to one after it. */
static bool follow_name(search_t *search, uint32_t name, uint32_t offset)
{
    if (name == TREE_NONE || is_judged(search->closure->judged, name)) {
        return true;
    }
    bool promised = is_promised(search->closure, name);
    for (uint32_t idx = g_first[slot_of(name)]; idx != TREE_NONE; idx = g_meanings[idx].next) {
        const tree_node_t *own = tree_node(g_pieces[g_meanings[idx].piece].node);
        bool function = promised && own->kind == TREE_FUNCTION && own->name == name;
        if (g_meanings[idx].name != name || function) {
            continue;
        }
        bool before = own->offset <= offset;
        add_chunk(search, g_meanings[idx].piece);
        if (!append(search, before ? "#before" : "#after", before ? 7U : 6U)) {
            return false;
        }
    }
    return search->error == NULL;
}

static bool append_word(search_t *search, const word_t *word)
{
    return append(search, g_text + word->offset, word->length) && follow_name(search, word->name, word->offset);
}

/* A pragma works on everything after it. */
static bool read_chunk(search_t *search, const piece_t *piece)
{
    for (uint32_t idx = 0U; idx < piece->begin; idx++) {
        if (g_words[idx].directive && !append_word(search, &g_words[idx])) {
            return false;
        }
    }
    for (uint32_t idx = piece->begin; idx < piece->end; idx++) {
        if (!append_word(search, &g_words[idx])) {
            return false;
        }
    }
    return append(search, "#end", 4U);
}

/* Each type of this name; an object or a function of the same name is no part of a struct. */
static bool add_types(uint32_t name, uint32_t *count)
{
    for (uint32_t idx = name == TREE_NONE ? TREE_NONE : g_first[slot_of(name)]; idx != TREE_NONE; idx = g_meanings[idx].next) {
        piece_t *piece = &g_pieces[g_meanings[idx].piece];
        tree_kind_t kind = tree_node(piece->node)->kind;
        if (g_meanings[idx].name != name || piece->typed == g_round || kind == TREE_FUNCTION || kind == TREE_VARIABLE) {
            continue;
        }
        if (*count >= (uint32_t)CHUNKS_MAX) {
            return false;
        }
        settle_words(piece);
        piece->typed = g_round;
        g_types[(*count)++] = g_meanings[idx].piece;
    }
    return true;
}

/* Nothing stands in the two structs, or in a type behind them, that the comparison by members does not see. An alignment, an attribute and the
 * type of a function all need a bracket. What cannot be followed to its end is not plain. */
static bool plain_types(const char *judged)
{
    uint32_t count = 0U;
    for (uint32_t word = 0U; word < g_word_count; word++) {
        uint32_t name = g_words[word].name;
        if (name != TREE_NONE && is_judged(judged, name) && !add_types(name, &count)) {
            return false;
        }
    }
    for (uint32_t idx = 0U; idx < count; idx++) {
        const piece_t *piece = &g_pieces[g_types[idx]];
        for (uint32_t word = piece->begin; word < piece->end; word++) {
            if (g_text[g_words[word].offset] == '(' || !add_types(g_words[word].name, &count)) {
                return false;
            }
        }
    }
    return true;
}

bool text_closure_read(const text_closure_t *closure, text_meaning_t *meaning, const char **error)
{
    memset(&g_search, 0, sizeof g_search);
    text_closure_t settled = *closure;
    g_search.closure = &settled;
    g_joined_length = 0U;
    g_round++;
    settled.judged = closure->judged != NULL && plain_types(closure->judged) ? closure->judged : NULL;
    bool valid = follow_name(&g_search, tree_name_find(closure->function), UINT32_MAX);
    if (valid && g_search.count == 0U) {
        g_search.error = "a promise has no function of its own for one of its parts";
    }
    for (uint32_t idx = 0U; idx < g_search.count && g_search.error == NULL; idx++) {
        if (!read_chunk(&g_search, &g_pieces[g_search.chunks[idx]])) {
            break;
        }
    }
    *error = g_search.error;
    meaning->open = g_search.open;
    promise_sha256_hex((const unsigned char *)g_joined, g_joined_length, meaning->digest);
    return g_search.error == NULL;
}
