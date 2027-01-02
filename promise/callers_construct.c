/* Which functions of a module hold a construct that the prover and the compiler may read differently, and which can reach one. */
#include "callers.h"

#include "agree_tokens.h"
#include "agree_tree.h"
#include "every_word.h"
#include "flow.h"
#include "objects.h"
#include "open_values.h"
#include "refusal.h"
#include "source_check.h"
#include "source_lex.h"
#include "text_patch.h"
#include "tree.h"

#include <stdio.h>
#include <string.h>

enum { SITES_MAX = 1U << 16, POINTER_CALLS_MAX = 1U << 16, MENTIONS_MAX = 1U << 18, NAME_SLOTS = 1U << 12, ASSERTIONS_MAX = 1U << 16 };

typedef struct {
    uint32_t source_index;
    size_t offset;
} place_t;

/* A function (or no function) names another one. `taken`: not as the start of a call, so its address may go anywhere. */
typedef struct {
    uint32_t from;
    uint32_t target;
    bool taken;
} mention_t;

/* `_Static_assert(...)` outside of every function. */
typedef struct {
    uint32_t source_index;
    size_t start;
    size_t end;
} assertion_t;

static place_t g_sites[SITES_MAX];
static uint32_t g_site_count;
static place_t g_pointer_calls[POINTER_CALLS_MAX];
static uint32_t g_pointer_call_count;
static mention_t g_mentions[MENTIONS_MAX];
static uint32_t g_mention_count;
static assertion_t g_assertions[ASSERTIONS_MAX];
static uint32_t g_assertion_count;
static uint32_t g_name_first[NAME_SLOTS];
static uint32_t g_name_next[CALLERS_MAX_DEFS];
/* The first place in a function that calls through a pointer. */
static uint32_t g_function_place[CALLERS_MAX_DEFS * 8U];
static uint32_t g_functions[CALLERS_MAX_DEFS * 8U];
static uint32_t g_function_count;
static bool g_everywhere;
static const char *g_construct_error;

static bool construct_fail(const char *message, const char **error)
{
    *error = message;
    return false;
}

static bool names_promise(void *ctx, const char *word, size_t length)
{
    (void)ctx;
    const callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < context->promise_count; index++) {
        if (strlen(context->promises[index].name) == length && memcmp(context->promises[index].name, word, length) == 0) {
            return true;
        }
    }
    return false;
}

static bool add_site(void *ctx, uint32_t source_index, size_t offset)
{
    (void)ctx;
    bool again = g_site_count > 0U && g_sites[g_site_count - 1U].source_index == source_index && g_sites[g_site_count - 1U].offset == offset;
    if (again) {
        return true;
    }
    if (g_site_count >= (uint32_t)SITES_MAX) {
        g_construct_error = "too many constructs in the sources";
        return true;
    }
    g_sites[g_site_count].source_index = source_index;
    g_sites[g_site_count++].offset = offset;
    return true;
}

bool callers_constructs_find(const char **error)
{
    static const binding_names_t names = {names_promise, NULL};
    g_site_count = 0U;
    g_pointer_call_count = 0U;
    g_everywhere = false;
    g_construct_error = NULL;
    if (!promise_sources_check_module(&names, add_site, NULL, error)) {
        return false;
    }
    return g_construct_error == NULL || construct_fail(g_construct_error, error);
}

/* The first units of the trees are the promises; the sources follow. What every caller reads, or what has no single place, holds for all. */
static void add_tree_site(void *ctx, const promise_refusal_place_t *place, promise_refusal_kind_t kind)
{
    (void)ctx;
    (void)kind;
    uint32_t promises = callers_context()->promise_file_count;
    if (place == NULL || place->unit < promises) {
        g_everywhere = true;
    } else {
        (void)add_site(NULL, place->unit - promises, place->offset);
    }
}

static uint32_t named_function(uint32_t node)
{
    while (node != TREE_NONE && (tree_node(node)->kind == TREE_CAST || tree_node(node)->kind == TREE_PAREN)) {
        node = tree_part(node, 0U);
    }
    if (node == TREE_NONE || tree_node(node)->kind != TREE_NAME || tree_node(node)->ref == TREE_NONE) {
        return TREE_NONE;
    }
    uint32_t declaration = tree_node(node)->ref;
    return tree_node(declaration)->kind == TREE_FUNCTION ? declaration : TREE_NONE;
}

static bool is_header_function(uint32_t function)
{
    return (tree_node(function)->flags & TREE_USER) == 0U;
}

static bool pointer_caller(uint32_t definition)
{
    for (uint32_t index = 0U; index < g_function_count; index++) {
        if (g_functions[index] == definition) {
            return g_function_place[index] != TREE_NONE;
        }
    }
    return false;
}

/* A call through a pointer, or the name of an inline function of a tool header that has one. */
static bool node_calls_pointer(uint32_t node)
{
    if (tree_node(node)->kind == TREE_CALL) {
        return named_function(tree_part(node, 0U)) == TREE_NONE;
    }
    uint32_t declaration = tree_node(node)->kind == TREE_NAME ? named_function(node) : TREE_NONE;
    uint32_t definition = declaration == TREE_NONE ? TREE_NONE : flow_definition(declaration);
    return definition != TREE_NONE && is_header_function(definition) && pointer_caller(definition);
}

static uint32_t place_of_pointer_call(uint32_t function)
{
    uint32_t end = tree_end(function);
    for (uint32_t node = function + 1U; node < end; node++) {
        if (!node_calls_pointer(node)) {
            continue;
        }
        uint32_t place = node;
        while (place != function && (tree_node(place)->flags & TREE_NOWHERE) != 0U) {
            place = tree_node(place)->parent;
        }
        return place;
    }
    return TREE_NONE;
}

static bool collect_functions(const char **error)
{
    g_function_count = 0U;
    for (uint32_t node = tree_unit_end(callers_context()->promise_file_count - 1U); node < tree_node_count(); node++) {
        if (tree_node(node)->kind != TREE_FUNCTION || (tree_node(node)->flags & TREE_BODY) == 0U) {
            continue;
        }
        if (g_function_count >= sizeof g_functions / sizeof g_functions[0]) {
            return construct_fail("too many functions in the sources", error);
        }
        g_function_place[g_function_count] = TREE_NONE;
        g_functions[g_function_count++] = node;
    }
    return true;
}

static void find_pointer_callers(void)
{
    for (bool more = true; more;) {
        more = false;
        for (uint32_t index = 0U; index < g_function_count; index++) {
            if (g_function_place[index] == TREE_NONE) {
                g_function_place[index] = place_of_pointer_call(g_functions[index]);
                more = more || g_function_place[index] != TREE_NONE;
            }
        }
    }
}

static bool collect_pointer_calls(const char **error)
{
    if (!collect_functions(error)) {
        return false;
    }
    find_pointer_callers();
    for (uint32_t index = 0U; index < g_function_count; index++) {
        uint32_t node = g_function_place[index];
        if (node == TREE_NONE || is_header_function(g_functions[index])) {
            continue;
        }
        if (g_pointer_call_count >= (uint32_t)POINTER_CALLS_MAX) {
            return construct_fail("too many calls through a pointer in the sources", error);
        }
        place_t *place = &g_pointer_calls[g_pointer_call_count++];
        place->source_index = tree_unit_of(node) - callers_context()->promise_file_count;
        place->offset = (size_t)tree_node(node)->offset;
    }
    return true;
}

static void move_places(place_t *places, uint32_t count)
{
    for (uint32_t index = 0U; index < count; index++) {
        uint32_t unit = places[index].source_index + callers_context()->promise_file_count;
        places[index].offset = text_patch_moved(unit, places[index].offset);
    }
}

static bool read_promise_tokens(const promised_names_t *names, const char **error)
{
    const callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < context->promise_file_count; index++) {
        const char *path = context->promise_files[index].input_path;
        size_t length = 0U;
        if (!callers_text_read(path, &length, error) || !promise_agree_tokens(context->text, length, path, error) ||
            !every_word_check(context->text, length, path, names, error)) {
            return false;
        }
    }
    return true;
}

static uint32_t list_units(tree_input_t *units)
{
    const callers_context_t *context = callers_context();
    const promise_source_list_t *list = promise_sources_active();
    uint32_t count = 0U;
    for (uint32_t index = 0U; index < context->promise_file_count; index++) {
        units[count].path = context->promise_files[index].input_path;
        units[count++].shown_path = context->promise_files[index].input_path;
    }
    for (uint32_t index = 0U; index < list->count; index++) {
        units[count].path = list->items[index].file_path;
        units[count++].shown_path = list->items[index].shown_path;
    }
    return count;
}

/* Both texts go through the same checks as in a proof, and every refusal becomes a place here. */
static bool find_refusals(const promise_opts_t *opts, const char **error)
{
    static tree_input_t units[PROMISE_UNITS_MAX];
    static char names[CALLERS_MAX_PROMISES][PROMISE_NAME_MAX];
    const callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < context->promise_count; index++) {
        (void)snprintf(names[index], sizeof names[index], "%s", context->promises[index].name);
    }
    promise_agree_input_t input = {units, list_units(units), names, context->promise_count, true};
    promise_refusal_visit(add_tree_site, NULL);
    promised_names_t promised = {names, context->promise_count};
    bool found = read_promise_tokens(&promised, error) && promise_agree_functions(opts, &input, context->promise_file_count, error);
    promise_refusal_visit(NULL, NULL);
    return found;
}

static bool stands_alone(const tree_node_t *item)
{
    bool function = item->kind == TREE_FUNCTION && (item->flags & TREE_BODY) != 0U;
    return function || strcmp(tree_name(item->word), "StaticAssertDecl") == 0;
}

/* The function or the assertion of a whole file around a place, or TREE_NONE. What stands between two parts, as `[[gnu::noinline]]`, counts with
 * the second one. */
static uint32_t part_around(uint32_t unit, size_t offset)
{
    uint32_t found = TREE_NONE;
    size_t before = 0U;
    for (uint32_t part = tree_node(tree_unit(unit)->first)->first; part != TREE_NONE; part = tree_node(part)->next) {
        const tree_node_t *item = tree_node(part);
        if ((item->flags & TREE_NOWHERE) != 0U) {
            continue;
        }
        size_t begin = before < item->offset ? before : item->offset;
        if (stands_alone(item) && begin <= offset && offset < item->end) {
            found = part;
        }
        before = item->end;
    }
    return found;
}

/* A function that holds a construct is not proved, so its text stays as it is. A construct outside of every function holds for all. */
static void leave_constructs(void)
{
    for (uint32_t index = 0U; index < g_site_count && !g_everywhere; index++) {
        uint32_t unit = g_sites[index].source_index + callers_context()->promise_file_count;
        uint32_t part = part_around(unit, g_sites[index].offset);
        if (part == TREE_NONE) {
            g_everywhere = true;
        } else if (tree_node(part)->kind == TREE_FUNCTION) {
            text_patch_drop(unit, tree_node(part)->offset, tree_node(part)->end);
        }
    }
}

/* The texts for the prover, with the changes of text_patch.h. When no caller is proved there is nothing to change. */
static bool change_texts(const char **error)
{
    callers_context_t *context = callers_context();
    leave_constructs();
    if (g_everywhere) {
        text_patch_reset();
        return true;
    }
    for (uint32_t index = 0U; index < context->promise_file_count; index++) {
        if (!text_patch_file(index, &context->promise_files[index].input_path, error)) {
            return false;
        }
    }
    return text_patch_sources(context->promise_file_count, error) && open_values_write_model(error);
}

bool callers_constructs_read_trees(const promise_opts_t *opts, const char **error)
{
    if (!find_refusals(opts, error)) {
        return false;
    }
    callers_requires_judge();
    if (!callers_mentions_collect(error) || !collect_pointer_calls(error) || !change_texts(error)) {
        return false;
    }
    move_places(g_sites, g_site_count);
    move_places(g_pointer_calls, g_pointer_call_count);
    return g_construct_error == NULL || construct_fail(g_construct_error, error);
}

static callers_def_t *def_at(const place_t *place)
{
    callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < context->def_count; index++) {
        callers_def_t *def = &context->defs[index];
        if (def->source_index == place->source_index && place->offset >= def->header_start && place->offset < def->body_end) {
            return def;
        }
    }
    return NULL;
}

static bool in_assertion(const place_t *place)
{
    for (uint32_t index = 0U; index < g_assertion_count; index++) {
        const assertion_t *item = &g_assertions[index];
        if (item->source_index == place->source_index && place->offset >= item->start && place->offset < item->end) {
            return true;
        }
    }
    return false;
}

static void place_sites(void)
{
    for (uint32_t index = 0U; index < g_site_count; index++) {
        callers_def_t *def = def_at(&g_sites[index]);
        if (def != NULL) {
            def->construct = true;
        } else if (!in_assertion(&g_sites[index])) {
            g_everywhere = true;
        }
    }
    for (uint32_t index = 0U; index < g_pointer_call_count; index++) {
        callers_def_t *def = def_at(&g_pointer_calls[index]);
        if (def == NULL) {
            g_everywhere = g_everywhere || g_site_count > 0U;
        } else {
            def->calls_pointer = true;
        }
    }
}

static uint32_t name_slot(const char *text, size_t length)
{
    uint32_t hash = 2166136261U;
    for (size_t index = 0U; index < length; index++) {
        hash = (hash ^ (uint32_t)(unsigned char)text[index]) * 16777619U;
    }
    return hash & ((uint32_t)NAME_SLOTS - 1U);
}

static void index_names(void)
{
    const callers_context_t *context = callers_context();
    memset(g_name_first, 0xff, sizeof g_name_first);
    for (uint32_t index = 0U; index < context->def_count; index++) {
        uint32_t slot = name_slot(context->defs[index].name, strlen(context->defs[index].name));
        g_name_next[index] = g_name_first[slot];
        g_name_first[slot] = index;
    }
}

static bool add_mentions(const src_tok_t *token, uint32_t source_index, uint32_t from, bool taken, const char **error)
{
    const callers_context_t *context = callers_context();
    const char *word = context->text + token->off;
    size_t length = token->len < (size_t)PROMISE_NAME_MAX ? token->len : (size_t)PROMISE_NAME_MAX - 1U;
    for (uint32_t index = g_name_first[name_slot(word, length)]; index != UINT32_MAX; index = g_name_next[index]) {
        const callers_def_t *target = &context->defs[index];
        bool visible = !target->is_static || target->source_index == source_index;
        bool itself = target->source_index == source_index && target->offset == token->off;
        if (!visible || itself || strlen(target->name) != length || memcmp(target->name, word, length) != 0) {
            continue;
        }
        if (g_mention_count >= (uint32_t)MENTIONS_MAX) {
            return construct_fail("too many names of functions in the sources", error);
        }
        mention_t *mention = &g_mentions[g_mention_count++];
        mention->from = from;
        mention->target = index;
        mention->taken = taken;
    }
    return true;
}

static uint32_t def_around(uint32_t source_index, size_t offset, uint32_t last)
{
    const callers_context_t *context = callers_context();
    for (uint32_t index = last; index < context->def_count; index++) {
        const callers_def_t *def = &context->defs[index];
        if (def->source_index == source_index && offset < def->body_end) {
            return index;
        }
    }
    return context->def_count;
}

static bool next_word(src_lex_t *lex, src_tok_t *token)
{
    while (src_lex_next(lex, token)) {
        if (token->kind != SRC_TOK_DIRECTIVE) {
            return token->kind != SRC_TOK_EOF;
        }
    }
    return false;
}

static bool starts_call(src_lex_t lex)
{
    src_tok_t next;
    return next_word(&lex, &next) && src_lex_tok_equals(&lex, &next, "(");
}

static bool read_mentions(uint32_t source_index, size_t length, const char **error)
{
    const callers_context_t *context = callers_context();
    src_lex_t lex;
    src_tok_t before = {SRC_TOK_EOF, 0U, 0U, 0U, 0U};
    src_tok_t token;
    uint32_t around = 0U;
    src_lex_init(&lex, context->text, length, "");
    while (next_word(&lex, &token)) {
        bool member = before.len > 0U && callers_member_sign(context->text, before.off);
        before = token;
        if (token.kind != SRC_TOK_IDENT || member) {
            continue;
        }
        around = def_around(source_index, token.off, around);
        bool inside = around < context->def_count && token.off >= context->defs[around].header_start;
        if (!add_mentions(&token, source_index, inside ? around : UINT32_MAX, !starts_call(lex), error)) {
            return false;
        }
    }
    return lex.error == NULL || construct_fail(lex.error, error);
}

/* One round: a function that names a function with a construct has one itself. Returns whether anything was new. */
static bool spread(void)
{
    callers_context_t *context = callers_context();
    bool more = false;
    bool escapes = false;
    for (uint32_t index = 0U; index < g_mention_count; index++) {
        const mention_t *mention = &g_mentions[index];
        if (!context->defs[mention->target].construct) {
            continue;
        }
        escapes = escapes || mention->taken;
        if (mention->from != UINT32_MAX && !context->defs[mention->from].construct) {
            context->defs[mention->from].construct = true;
            more = true;
        }
    }
    for (uint32_t index = 0U; escapes && index < context->def_count; index++) {
        callers_def_t *def = &context->defs[index];
        more = more || (def->calls_pointer && !def->construct);
        def->construct = def->construct || def->calls_pointer;
    }
    return more;
}

/* The end of the brackets, or 0: a type or a pragma in them may reach what follows. */
static size_t assertion_end(src_lex_t lex)
{
    src_tok_t token;
    uint32_t depth = 0U;
    while (src_lex_next(&lex, &token) && token.kind != SRC_TOK_EOF) {
        if (token.kind == SRC_TOK_DIRECTIVE || src_lex_tok_equals(&lex, &token, "{") || src_lex_tok_equals(&lex, &token, "_Pragma") || src_lex_tok_equals(&lex, &token, ";")) {
            return 0U;
        }
        depth += src_lex_tok_equals(&lex, &token, "(") ? 1U : 0U;
        if (src_lex_tok_equals(&lex, &token, ")") && --depth == 0U) {
            return token.off;
        }
    }
    return 0U;
}

static bool read_assertions(uint32_t source_index, size_t length, const char **error)
{
    src_lex_t lex;
    src_tok_t token;
    uint32_t braces = 0U;
    src_lex_init(&lex, callers_context()->text, length, "");
    while (next_word(&lex, &token)) {
        braces += src_lex_tok_equals(&lex, &token, "{") ? 1U : 0U;
        braces -= src_lex_tok_equals(&lex, &token, "}") && braces > 0U ? 1U : 0U;
        if (braces > 0U || !src_lex_tok_equals(&lex, &token, "_Static_assert")) {
            continue;
        }
        if (g_assertion_count >= (uint32_t)ASSERTIONS_MAX) {
            return construct_fail("too many static assertions in the sources", error);
        }
        assertion_t assertion = {source_index, token.off, assertion_end(lex)};
        g_assertions[g_assertion_count++] = assertion;
    }
    return lex.error == NULL || construct_fail(lex.error, error);
}

static bool find_assertions(const char **error)
{
    const promise_source_list_t *list = promise_sources_active();
    g_assertion_count = 0U;
    for (uint32_t index = 0U; g_site_count > 0U && index < list->count; index++) {
        size_t length = 0U;
        if (!callers_text_read(list->items[index].file_path, &length, error) || !read_assertions(index, length, error)) {
            return false;
        }
    }
    return true;
}

bool callers_constructs_assign(const char **error)
{
    const promise_source_list_t *list = promise_sources_active();
    if (!find_assertions(error)) {
        return false;
    }
    place_sites();
    if (g_everywhere || g_site_count == 0U) {
        return true;
    }
    index_names();
    g_mention_count = 0U;
    for (uint32_t index = 0U; index < list->count; index++) {
        size_t length = 0U;
        if (!callers_text_read(list->items[index].file_path, &length, error) || !read_mentions(index, length, error)) {
            return false;
        }
    }
    while (spread()) {
    }
    return true;
}

bool callers_constructs_everywhere(void)
{
    return g_everywhere;
}
