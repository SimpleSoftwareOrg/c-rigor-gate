#include "agree_tree.h"

#include "alignments.h"
#include "allowed_c.h"
#include "compiler_numbers.h"
#include "computed_sizes.h"
#include "constant_values.h"
#include "enums.h"
#include "fixed_floats.h"
#include "flow.h"
#include "jumps.h"
#include "library_rules.h"
#include "lifetimes.h"
#include "links.h"
#include "made_texts.h"
#include "objects.h"
#include "overrides.h"
#include "own_words.h"
#include "offset_values.h"
#include "open_places.h"
#include "open_values.h"
#include "record_layouts.h"
#include "refusal.h"
#include "sources.h"
#include "text_marks.h"
#include "tree.h"
#include "type_facts.h"
#include "unions.h"
#include "views.h"

#include <stdio.h>
#include <string.h>

enum { REACHED_MAX = 1U << 13 };

static uint32_t g_reached[REACHED_MAX];
static uint32_t g_reached_count;
static bool g_too_many;
static uint32_t g_unit;
static const char *g_function_name;
static const char *g_error;
/* All functions of the product are checked, not only what a promise reaches. */
static bool g_every;

static void refuse_place(uint32_t unit, uint32_t offset, promise_refusal_kind_t kind, const char *name)
{
    static char file[PROMISE_PATH_MAX];
    uint32_t line = 0U;
    promise_refusal_place_t place = {unit, (size_t)offset};
    if (promise_refusal_visited() || !tree_place(unit, offset, file, sizeof file, &line)) {
        (void)snprintf(file, sizeof file, "%s", tree_unit(unit)->shown_path);
    }
    promise_refuse(kind, &place, file, line, name);
}

static void refuse_at(uint32_t node, promise_refusal_kind_t kind, const char *name)
{
    while (tree_node(node)->parent != TREE_NONE && (tree_node(node)->flags & TREE_NOWHERE) != 0U) {
        node = tree_node(node)->parent;
    }
    refuse_place(g_unit, tree_node(node)->offset, kind, name);
}

static void report_order(uint32_t node, bool unknown)
{
    if (!promise_refusal()->active) {
        refuse_at(node, unknown ? REFUSE_UNKNOWN : REFUSE_ORDER, g_function_name);
    }
}

static void give_temporary(uint32_t node);

static void give_temporary_to_part(uint32_t node, uint32_t number)
{
    uint32_t part = tree_part(node, number);
    if (part != TREE_NONE) {
        give_temporary(part);
    }
}

/* The struct literals whose value an expression may have. */
static void give_temporary(uint32_t node)
{
    const tree_node_t *item = tree_node(node);
    if (item->kind == TREE_COMPOUND_LITERAL) {
        const char *error = NULL;
        if (!text_patch_temporary(g_unit, item->offset, &error)) {
            g_error = error;
        }
    } else if (item->kind == TREE_PAREN || item->kind == TREE_CAST) {
        give_temporary_to_part(node, 0U);
    } else if (item->kind == TREE_CONDITIONAL) {
        give_temporary_to_part(node, 1U);
        give_temporary_to_part(node, 2U);
    } else if (item->kind == TREE_BINARY && (item->op == OP_COMMA || item->op == OP_ASSIGN)) {
        give_temporary_to_part(node, 1U);
    } else if (item->kind == TREE_MEMBER && (item->flags & TREE_ARROW) == 0U && objects_fresh(node)) {
        refuse_at(node, REFUSE_SELF_ASSIGNMENT, g_function_name);
    }
}

static bool stores_record(uint32_t node)
{
    const tree_node_t *item = tree_node(node);
    return item->kind == TREE_BINARY && item->op == OP_ASSIGN && item->type == TYPE_RECORD;
}

/* `struct pair pair = {1, pair.first}`: the name already stands for the object that is being built. */
static bool begins_with_itself(uint32_t node)
{
    uint32_t value = tree_node(node)->kind == TREE_VARIABLE ? tree_part(node, 0U) : TREE_NONE;
    uint32_t end = value == TREE_NONE ? 0U : tree_end(value);
    uint32_t place = value;
    while (value != TREE_NONE && place < end) {
        const tree_node_t *item = tree_node(place);
        if (item->kind == TREE_NAME && item->ref == node) {
            return true;
        }
        place = item->kind == TREE_LITERAL ? tree_end(place) : place + 1U;
    }
    return false;
}

static void reach(uint32_t declaration)
{
    uint32_t definition = flow_definition(declaration);
    if (definition == TREE_NONE) {
        return;
    }
    for (uint32_t idx = 0U; idx < g_reached_count; idx++) {
        if (g_reached[idx] == definition) {
            return;
        }
    }
    if (g_reached_count >= (uint32_t)REACHED_MAX) {
        g_too_many = true;
        return;
    }
    g_reached[g_reached_count++] = definition;
}

/* When all functions are checked, the body of a header function stands for the place that names it. */
static void name_header_body(uint32_t node)
{
    uint32_t definition = flow_definition(tree_node(node)->ref);
    if (definition != TREE_NONE && !tree_in_product(definition)) {
        g_unit = tree_unit_of(node);
        refuse_at(node, REFUSE_HEADER_BODY, tree_name(tree_node(node)->name));
    }
}

static void reach_names(uint32_t first, uint32_t end)
{
    for (uint32_t node = first; node < end; node++) {
        if (tree_node(node)->kind != TREE_NAME || tree_node(node)->ref == TREE_NONE) {
            continue;
        }
        if (g_every) {
            name_header_body(node);
        } else {
            reach(tree_node(node)->ref);
        }
    }
}

/* A function that a table of the program names. */
static void reach_tables(void)
{
    for (uint32_t node = 0U; node < tree_node_count(); node++) {
        if (tree_node(node)->kind == TREE_VARIABLE && (tree_node(node)->flags & TREE_FILE_SCOPE) != 0U) {
            reach_names(node, tree_end(node));
        }
    }
}

/* The functions that the prover calls itself. */
static void reach_roots(const promise_agree_input_t *input)
{
    static const char *const parts[] = {"_requires", "_ensures", "_run"};
    uint32_t part_count = input->whole ? 3U : 2U;
    char name[PROMISE_NAME_MAX + 16U];
    uint32_t end = tree_unit_end(0U);
    for (uint32_t idx = 0U; idx < input->name_count * part_count; idx++) {
        (void)snprintf(name, sizeof name, "%s%s", input->names[idx / part_count], parts[idx % part_count]);
        uint32_t wanted = tree_name_find(name);
        for (uint32_t node = 0U; node < end; node++) {
            if (wanted != TREE_NONE && tree_node(node)->kind == TREE_FUNCTION && tree_node(node)->name == wanted) {
                reach(node);
            }
        }
    }
}

/* A constant that does not fit an int, or an enum with a type of its own (`enum kind : unsigned char`). */
static void check_constants(void)
{
    uint32_t end = 0U;
    for (uint32_t node = 0U; node < tree_node_count(); node++) {
        const tree_node_t *item = tree_node(node);
        if ((item->flags & TREE_USER) != 0U) {
            end = tree_end(node);
        }
        uint32_t constant = item->kind == TREE_NAME && item->ref != TREE_NONE ? item->ref : node;
        if (node < end && (tree_node(constant)->flags & TREE_NOT_INT) != 0U) {
            g_unit = tree_unit_of(node);
            refuse_at(node, REFUSE_ENUM_CONSTANT, tree_name(tree_node(constant)->name));
            if (promise_refusal()->active) {
                return;
            }
        }
    }
}

static void report_view(uint32_t node, promise_refusal_kind_t kind, const char *name)
{
    if (!promise_refusal()->active) {
        g_unit = tree_unit_of(node);
        refuse_at(node, kind, name == NULL ? g_function_name : name);
    }
}

static void report_size(uint32_t unit, uint32_t offset, promise_refusal_kind_t kind, const char *word)
{
    refuse_place(unit, offset, kind, word);
}

/* Two files that do not agree about a name are wrong together, and the compiler tells only the first list of a file with a value twice: no
 * single place stands for that. */
static void report_whole(uint32_t node, promise_refusal_kind_t kind, const char *name)
{
    if (promise_refusal_visited()) {
        promise_refuse(kind, NULL, "", 0U, name);
    } else {
        report_view(node, kind, name);
    }
}

static bool called_at_once(uint32_t node)
{
    uint32_t parent = tree_node(node)->parent;
    while (tree_node(parent)->kind == TREE_CAST || tree_node(parent)->kind == TREE_PAREN) {
        node = parent;
        parent = tree_node(parent)->parent;
    }
    return tree_node(parent)->kind == TREE_CALL && tree_part(parent, 0U) == node;
}

/* A name of a function without a body here. Without its header a function may be the module's own: the guard then looks whether the prover
 * brings a body for it. */
static bool unknown_library(uint32_t node)
{
    const tree_node_t *name = tree_node(node);
    if (name->kind == TREE_NAME && name->ref == TREE_NONE && strchr(tree_name(name->text), '(') != NULL) {
        return library_kind(tree_name(name->name)) == LIBRARY_UNKNOWN;
    }
    if (name->kind != TREE_NAME || name->ref == TREE_NONE || tree_node(name->ref)->kind != TREE_FUNCTION ||
        flow_definition(name->ref) != TREE_NONE) {
        return false;
    }
    bool own = tree_in_product(name->ref);
    bool known = library_kind(tree_name(tree_node(name->ref)->name)) != LIBRARY_UNKNOWN;
    return (!own && !known) || (known && !called_at_once(node));
}

static bool float_step(uint32_t node)
{
    const tree_node_t *item = tree_node(node);
    return item->kind == TREE_UNARY && item->op == OP_STEP && item->type == TYPE_FLOATING;
}

static void check_memory(uint32_t first, uint32_t end)
{
    const char *error = NULL;
    if (!views_check(first, end, report_view, &error)) {
        g_error = error;
    }
}

static void check_library(uint32_t first, uint32_t end)
{
    for (uint32_t node = first; node < end; node++) {
        if (unknown_library(node)) {
            report_view(node, REFUSE_LIBRARY, tree_name(tree_node(node)->name));
        }
    }
}

/* The gate does not know what an object of the C library holds. */
static bool object_of_header(uint32_t node)
{
    const tree_node_t *name = tree_node(node);
    if (name->kind != TREE_NAME || name->ref == TREE_NONE || tree_node(name->ref)->kind != TREE_VARIABLE) {
        return false;
    }
    return !tree_in_product(name->ref);
}

/* A function of the product that a header of the C library declares too, with words that no check reads. */
static bool shared_with_header(uint32_t node)
{
    if (tree_node(node)->kind != TREE_FUNCTION || tree_in_product(node)) {
        return false;
    }
    uint32_t definition = flow_definition(node);
    return definition != TREE_NONE && tree_in_product(definition);
}

static bool bit_field(uint32_t node)
{
    const tree_node_t *item = tree_node(node);
    return item->kind == TREE_MEMBER && item->ref != TREE_NONE && (tree_node(item->ref)->flags & TREE_BITS) != 0U;
}

/* When all functions are checked, such an object of a whole file concerns the places that name it. */
static uint32_t frozen_object(uint32_t node)
{
    bool declares = tree_node(node)->kind == TREE_VARIABLE && (tree_node(node)->flags & TREE_FILE_SCOPE) != 0U;
    return g_every && declares ? TREE_NONE : lifetimes_frozen(node);
}

/* The same for the body of a function and for what the compiler computes itself. */
static void check_numbers(uint32_t first, uint32_t end)
{
    for (uint32_t node = first; node < end; node++) {
        uint32_t frozen = frozen_object(node);
        if (enum_as_number(node)) {
            report_view(node, enum_unknown(node) ? REFUSE_STRANGE_TYPE : REFUSE_ENUM, NULL);
        } else if (frozen != TREE_NONE) {
            report_view(g_every ? node : frozen, REFUSE_FROZEN, tree_name(tree_node(frozen)->name));
        } else if (object_of_header(node)) {
            report_view(node, REFUSE_HEADER_BODY, tree_name(tree_node(node)->name));
        } else if (bit_field(node)) {
            report_view(node, REFUSE_BIT_FIELD, NULL);
        } else if (lifetimes_lasting_literal(node)) {
            report_view(node, REFUSE_LASTING_LITERAL, NULL);
        }
    }
}

static void check_tails(uint32_t variable)
{
    uint32_t end = tree_end(variable);
    for (uint32_t node = variable; node < end; node++) {
        if (unions_leave_tail(node)) {
            report_view(node, REFUSE_UNION_TAIL, NULL);
        }
    }
}

/* What the compiler builds before the first call: the same rules for the values that a program starts with. */
static void check_static_data(void)
{
    for (uint32_t node = 0U; node < tree_node_count(); node++) {
        const tree_node_t *item = tree_node(node);
        bool product = (item->flags & TREE_FILE_SCOPE) != 0U && (item->flags & TREE_USER) != 0U;
        if (shared_with_header(node)) {
            report_view(flow_definition(node), REFUSE_HEADER_BODY, tree_name(item->name));
        }
        if (product && item->kind != TREE_FUNCTION) {
            g_function_name = tree_name(item->name);
            check_numbers(node, tree_end(node));
        }
        if (product && item->kind == TREE_VARIABLE) {
            check_memory(node, tree_end(node));
            fixed_floats_check(node, report_view);
            check_tails(node);
            check_library(node, tree_end(node));
        }
    }
}

static void check_nodes(uint32_t function, uint32_t end)
{
    bool jumps = lifetimes_jump(function, end);
    for (uint32_t node = function; node < end; node++) {
        if (lifetimes_literal(node, jumps)) {
            refuse_at(node, REFUSE_LITERAL_LIFE, g_function_name);
        } else if (unions_leave_tail(node)) {
            refuse_at(node, REFUSE_UNION_TAIL, g_function_name);
        } else if (jumps_past(node)) {
            refuse_at(node, REFUSE_JUMPED_OVER, g_function_name);
        } else if (begins_with_itself(node)) {
            refuse_at(node, REFUSE_SELF_ASSIGNMENT, g_function_name);
        } else if (tree_node(node)->kind == TREE_VARIABLE && (tree_node(node)->flags & TREE_STATIC) != 0U) {
            fixed_floats_check(node, report_view);
        } else if (float_step(node)) {
            refuse_at(node, REFUSE_FLOAT_STEP, g_function_name);
        } else if (open_places_chain(node)) {
            refuse_at(node, REFUSE_COPY_CHAIN, g_function_name);
        } else if (stores_record(node)) {
            give_temporary_to_part(node, 1U);
        }
    }
}

static void check_function(uint32_t function)
{
    uint32_t end = tree_end(function);
    g_unit = tree_unit_of(function);
    g_function_name = tree_name(tree_node(function)->name);
    made_texts_check(function);
    check_library(function, end);
    if (!tree_in_product(function)) {
        refuse_at(function, REFUSE_HEADER_BODY, g_function_name);
        return;
    }
    check_numbers(function, end);
    check_nodes(function, end);
    check_memory(function, end);
    if (g_error == NULL && !open_values_mark(function, &g_error)) {
        return;
    }
    allowed_c_check(function, g_every, report_view);
    reach_names(function, end);
}

/* The order check follows the calls, so a caller would speak for what its helper holds: it comes when everything else is right. */
static void check_order(uint32_t function)
{
    static effects_t effects;
    memset(&effects, 0, sizeof effects);
    g_unit = tree_unit_of(function);
    g_function_name = tree_name(tree_node(function)->name);
    for (uint32_t part = tree_node(function)->first; part != TREE_NONE; part = tree_node(part)->next) {
        flow_effects(part, &effects, report_order);
    }
}

/* The promise is about the library: its functions must not have a body in the text of the promise. */
static void check_bodies(char names[][PROMISE_NAME_MAX], uint32_t count, uint32_t end)
{
    for (uint32_t idx = 0U; idx < count; idx++) {
        uint32_t wanted = tree_name_find(names[idx]);
        for (uint32_t node = 0U; wanted != TREE_NONE && node < end; node++) {
            const tree_node_t *item = tree_node(node);
            if (item->kind == TREE_FUNCTION && item->name == wanted && (item->flags & TREE_BODY) != 0U) {
                g_unit = tree_unit_of(node);
                refuse_at(node, REFUSE_BODY, names[idx]);
            }
        }
    }
}

static bool load_units(const promise_opts_t *opts, const promise_agree_input_t *input, const char **error)
{
    tree_reset();
    offset_values_reset();
    compiler_numbers_reset();
    for (uint32_t idx = 0U; idx < input->unit_count; idx++) {
        if (!tree_load(opts, &input->units[idx], error)) {
            return false;
        }
    }
    return objects_collect(error) && flow_collect(error) && type_facts_collect(error) && made_texts_collect(error) &&
           constant_values_mark(opts, error) && offset_values_mark(error) && record_layouts_mark(opts, error) && allowed_c_collect(error);
}

static bool begin_check(const promise_opts_t *opts, const promise_agree_input_t *input, const char **error)
{
    text_patch_reset();
    text_marks_reset();
    views_reset();
    g_reached_count = 0U;
    g_too_many = false;
    g_error = NULL;
    return load_units(opts, input, error);
}

/* A function that holds a construct is not proved, so its text stays as it is. */
static void check_every_function(void)
{
    for (uint32_t node = 0U; node < tree_node_count() && g_error == NULL; node++) {
        const tree_node_t *item = tree_node(node);
        if (item->kind != TREE_FUNCTION || (item->flags & TREE_BODY) == 0U || !tree_in_product(node)) {
            continue;
        }
        uint32_t before = promise_refusal_count();
        check_function(node);
        check_order(node);
        if (promise_refusal_count() != before) {
            text_patch_drop(tree_unit_of(node), item->offset, item->end);
        }
    }
}

static void check_functions(void)
{
    if (g_every) {
        check_every_function();
        return;
    }
    for (uint32_t idx = 0U; idx < g_reached_count && !promise_refusal()->active; idx++) {
        check_function(g_reached[idx]);
    }
    for (uint32_t idx = 0U; idx < g_reached_count && !promise_refusal()->active; idx++) {
        check_order(g_reached[idx]);
    }
}

/* All checks of the trees. The check of callers runs them too, for all functions: a new check belongs here. */
static bool check_program(const promise_opts_t *opts, const char **error)
{
    if (!overrides_check(opts, report_whole, error) || !alignments_mark(report_view, error)) {
        return false;
    }
    unions_check_types(report_view);
    made_texts_check_outside();
    reach_tables();
    check_static_data();
    if (!computed_sizes_check(report_size, error) || !links_check(report_whole, error)) {
        return false;
    }
    constant_values_check(report_size);
    record_layouts_check(report_view);
    check_functions();
    check_constants();
    if (g_error == NULL && !views_finish(report_view, &g_error)) {
        *error = g_error;
        return false;
    }
    return true;
}

static bool finish_check(bool declares, const char **error)
{
    if (g_too_many) {
        g_error = "the promise reaches too many functions for the order check";
    }
    if (declares && g_error == NULL && !promise_refusal()->active) {
        (void)open_values_declare(&g_error);
    }
    *error = g_error;
    return g_error == NULL;
}

bool promise_agree_tree(const promise_opts_t *opts, const promise_agree_input_t *input, const char **error)
{
    g_every = false;
    if (!begin_check(opts, input, error)) {
        return false;
    }
    reach_roots(input);
    own_words_t words = {input->names, input->name_count, 1U};
    if (!check_program(opts, error) || !own_words_check(&words, report_view, error)) {
        return false;
    }
    if (input->whole) {
        check_bodies(input->names, input->name_count, tree_unit_end(0U));
    }
    return finish_check(input->whole, error);
}

bool promise_agree_functions(const promise_opts_t *opts, const promise_agree_input_t *input, uint32_t promise_units, const char **error)
{
    g_every = true;
    bool checked = begin_check(opts, input, error) && check_program(opts, error);
    own_words_t words = {input->names, input->name_count, promise_units};
    checked = checked && own_words_check(&words, report_view, error);
    if (checked) {
        check_bodies(input->names, input->name_count, tree_unit_end(promise_units - 1U));
    }
    g_every = false;
    return checked && finish_check(true, error);
}

bool promise_agree_proof(const promise_opts_t *opts, char names[][PROMISE_NAME_MAX], uint32_t count, const char **error)
{
    static tree_input_t units[PROMISE_SOURCE_MAX + 1U];
    const promise_source_list_t *list = promise_sources_active();
    units[0].path = opts->input_path;
    units[0].shown_path = opts->input_path;
    for (uint32_t idx = 0U; idx < list->count; idx++) {
        units[idx + 1U].path = list->items[idx].file_path;
        units[idx + 1U].shown_path = list->items[idx].shown_path;
    }
    promise_agree_input_t input = {units, list->count + 1U, names, count, true};
    return promise_agree_tree(opts, &input, error);
}

void promise_agree_refuse_library(const char *name)
{
    uint32_t wanted = tree_name_find(name);
    for (uint32_t node = 0U; node < tree_node_count(); node++) {
        const tree_node_t *item = tree_node(node);
        if (item->kind == TREE_NAME && item->ref != TREE_NONE && tree_node(item->ref)->kind == TREE_FUNCTION &&
            tree_node(item->ref)->name == wanted) {
            report_view(node, REFUSE_LIBRARY, name);
            return;
        }
    }
    promise_refuse(REFUSE_LIBRARY, NULL, "the prover", 0U, name);
}
