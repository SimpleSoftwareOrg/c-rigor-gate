#include "made_texts.h"

#include "refusal.h"
#include "source_lex.h"
#include "tree.h"

#include <string.h>

enum { PLACES_MAX = 1U << 16 };

typedef struct {
    uint32_t unit;
    uint32_t offset;
    const char *word;
    promise_refusal_kind_t kind;
    bool inside;
} place_t;

static place_t g_places[PLACES_MAX];
static uint32_t g_place_count;

/* `form` has 0 for a digit, a for a letter, _ for a digit or a space. */
static bool has_form(const char *text, size_t length, const char *form)
{
    size_t size = strlen(form);
    for (size_t idx = 0U; idx < size && size <= length; idx++) {
        bool digit = text[idx] >= '0' && text[idx] <= '9';
        bool letter = (text[idx] >= 'a' && text[idx] <= 'z') || (text[idx] >= 'A' && text[idx] <= 'Z');
        bool fits = form[idx] == '0' ? digit : form[idx] == 'a' ? letter : form[idx] == '_' ? digit || text[idx] == ' ' : text[idx] == form[idx];
        if (!fits) {
            return false;
        }
    }
    return size <= length;
}

static bool holds_time(const char *text, size_t length)
{
    for (size_t idx = 0U; idx < length; idx++) {
        if (has_form(text + idx, length - idx, "00:00:00") || has_form(text + idx, length - idx, "aaa _0 0000")) {
            return true;
        }
    }
    return false;
}

static const char *made_word(const src_lex_t *lex, const src_tok_t *token)
{
    static const char *const words[] = {"__func__", "__FUNCTION__", "__PRETTY_FUNCTION__"};
    for (size_t idx = 0U; token->kind == SRC_TOK_IDENT && idx < sizeof words / sizeof words[0]; idx++) {
        if (src_lex_tok_equals(lex, token, words[idx])) {
            return words[idx];
        }
    }
    return NULL;
}

static bool add_place(const place_t *place, const char **error)
{
    if (g_place_count >= (uint32_t)PLACES_MAX) {
        *error = "too many texts that a tool makes up";
        return false;
    }
    g_places[g_place_count++] = *place;
    return true;
}

static bool collect_unit(uint32_t unit, const char **error)
{
    const char *text = NULL;
    size_t length = 0U;
    src_lex_t lex;
    src_tok_t token;
    if (!tree_text(unit, &text, &length)) {
        *error = "cannot read a text again";
        return false;
    }
    src_lex_init(&lex, text, length, tree_unit(unit)->shown_path);
    lex.headers = true;
    while (src_lex_next(&lex, &token)) {
        if (token.kind == SRC_TOK_EOF) {
            return true;
        }
        const char *word = made_word(&lex, &token);
        bool time = token.kind == SRC_TOK_STRING && holds_time(text + token.off, token.len);
        place_t place = {unit, (uint32_t)token.off, word, time ? REFUSE_BUILD_TIME : REFUSE_FUNCTION_NAME, false};
        if ((time || word != NULL) && !add_place(&place, error)) {
            return false;
        }
    }
    *error = lex.error != NULL ? lex.error : "cannot read a text again";
    return false;
}

static bool stands_in(const place_t *place, uint32_t node)
{
    const tree_node_t *item = tree_node(node);
    return place->offset >= item->offset && place->offset < item->end && tree_unit_of(node) == place->unit;
}

static void note_inside(place_t *place)
{
    uint32_t top = tree_node(tree_unit(place->unit)->first)->first;
    for (uint32_t node = top; node != TREE_NONE && !place->inside; node = tree_node(node)->next) {
        const tree_node_t *item = tree_node(node);
        bool body = item->kind == TREE_FUNCTION && (item->flags & TREE_BODY) != 0U && (item->flags & TREE_NOWHERE) == 0U;
        place->inside = body && stands_in(place, node);
    }
}

bool made_texts_collect(const char **error)
{
    g_place_count = 0U;
    for (uint32_t unit = 0U; unit < tree_unit_count(); unit++) {
        if (!collect_unit(unit, error)) {
            return false;
        }
    }
    for (uint32_t idx = 0U; idx < g_place_count; idx++) {
        note_inside(&g_places[idx]);
    }
    return true;
}

static void refuse(const place_t *place)
{
    char file[PROMISE_PATH_MAX];
    uint32_t line = 0U;
    promise_refusal_place_t where = {place->unit, (size_t)place->offset};
    bool known = !promise_refusal()->active && !promise_refusal_visited() && tree_place(place->unit, place->offset, file, sizeof file, &line);
    promise_refuse(place->kind, &where, known ? file : tree_unit(place->unit)->shown_path, line, place->word);
}

void made_texts_check(uint32_t function)
{
    for (uint32_t idx = 0U; idx < g_place_count; idx++) {
        if (stands_in(&g_places[idx], function)) {
            refuse(&g_places[idx]);
        }
    }
}

void made_texts_check_outside(void)
{
    for (uint32_t idx = 0U; idx < g_place_count; idx++) {
        if (!g_places[idx].inside) {
            refuse(&g_places[idx]);
        }
    }
}
