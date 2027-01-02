#include "allowed_c.h"

#include "allowed_list.h"
#include "allowed_types.h"
#include "objects.h"
#include "offset_values.h"
#include "tree.h"
#include "type_facts.h"

#include <stddef.h>
#include <string.h>

enum { FAULTS_MAX = 1U << 14 };

/* A name whose object or function is declared with something that is not on the lists. */
typedef struct {
    uint32_t name;
    uint32_t node;
    promise_refusal_kind_t kind;
    const char *word;
} fault_t;

/* A declaration of a kind that the lists do not know, or an enum with a fault: its constants may stand in the size of a type, and the tree
 * does not show that. Nobody can say whom it concerns, so it counts for every function of every text. */
static fault_t g_strange;
static fault_t g_faults[FAULTS_MAX];
static uint32_t g_fault_count;
static bool g_too_many;
static uint32_t g_declared;
static allowed_report_t g_report;

static const char *word_of(uint32_t node)
{
    return tree_name(tree_node(node)->word);
}

static bool is(uint32_t node, const char *word)
{
    return node != TREE_NONE && strcmp(word_of(node), word) == 0;
}

static bool ends_with(const char *word, const char *ending)
{
    size_t length = strlen(word);
    size_t tail = strlen(ending);
    return length >= tail && strcmp(word + length - tail, ending) == 0;
}

static bool is_expression(uint32_t node)
{
    const tree_node_t *item = tree_node(node);
    return item->kind >= TREE_BINARY && item->kind <= TREE_LITERAL;
}

/* The number of a node among the parts of its parent. */
static uint32_t number_of(uint32_t node)
{
    uint32_t number = 0U;
    for (uint32_t part = tree_node(tree_node(node)->parent)->first; part != node; part = tree_node(part)->next) {
        number++;
    }
    return number;
}

/* A statement as the parent: only its condition gives a value to somebody. */
static uint32_t place_in_statement(uint32_t parent, uint32_t node)
{
    uint32_t number = number_of(node);
    bool last = tree_node(node)->next == TREE_NONE;
    if (is(parent, "ForStmt")) {
        return last ? PLACE_ALONE : number == 0U || number == 3U ? PLACE_HEAD : PLACE_PART;
    }
    if (is(parent, "IfStmt")) {
        return number == 0U ? PLACE_PART : PLACE_ALONE;
    }
    if (is(parent, "DoStmt")) {
        return number == 0U ? PLACE_ALONE : PLACE_PART;
    }
    return last || is(parent, "CompoundStmt") ? PLACE_ALONE : PLACE_PART;
}

static uint32_t place_of(uint32_t node);

static uint32_t place_in_expression(uint32_t parent, uint32_t node)
{
    const tree_node_t *item = tree_node(parent);
    bool first = tree_part(parent, 0U) == node;
    if (item->kind == TREE_BINARY && item->op == OP_COMMA) {
        return place_of(parent);
    }
    if (item->kind == TREE_CAST && strcmp(tree_name(item->act), "ToVoid") == 0) {
        return place_of(parent);
    }
    if (item->kind == TREE_CONDITIONAL && item->type == TYPE_RECORD && !first) {
        return place_of(parent);
    }
    bool whole = item->kind == TREE_INIT_LIST || item->kind == TREE_COMPOUND_LITERAL || (item->kind == TREE_CALL && !first) ||
                 (item->kind == TREE_BINARY && item->op == OP_ASSIGN && !first);
    return whole ? PLACE_WHOLE : PLACE_PART;
}

static uint32_t place_of(uint32_t node)
{
    uint32_t parent = tree_node(node)->parent;
    while (tree_node(parent)->kind == TREE_PAREN) {
        node = parent;
        parent = tree_node(parent)->parent;
    }
    switch (tree_node(parent)->kind) {
    case TREE_VARIABLE:
    case TREE_RETURN:
        return PLACE_WHOLE;
    case TREE_STATEMENT:
    case TREE_BLOCK:
        return place_in_statement(parent, node);
    default:
        return place_in_expression(parent, node);
    }
}

static void say(uint32_t node, promise_refusal_kind_t kind, const char *word)
{
    g_report(node, kind, word);
}

/* What the compiler itself adds to a function of the C library is the same with and without a header. */
static void check_attribute(uint32_t node)
{
    bool written = (tree_node(node)->flags & TREE_MADE) == 0U;
    if (written && !allowed_attribute(word_of(node))) {
        say(node, REFUSE_OTHER_WORD, word_of(node));
    }
}

static uint32_t places_of_kind(uint32_t node)
{
    if (is(node, "OffsetOfExpr")) {
        return offset_values_known(tree_unit_of(node), tree_node(node)->offset) ? PLACE_ALL : 0U;
    }
    return allowed_kind(word_of(node));
}

/* The parts of a typedef are its type once more, with words like PointerType. The type is judged where the name is used. */
static bool part_of_typedef(uint32_t node)
{
    while (ends_with(word_of(node), "Type") && tree_node(node)->parent != TREE_NONE) {
        node = tree_node(node)->parent;
    }
    return (tree_node(node)->flags & TREE_TYPEDEF) != 0U;
}

static bool check_place(uint32_t node)
{
    uint32_t places = places_of_kind(node);
    if (places == 0U || (is_expression(node) && (places & place_of(node)) == 0U)) {
        say(node, places == 0U ? REFUSE_OTHER_KIND : REFUSE_VALUE_OF_CHANGE, word_of(node));
        return false;
    }
    return true;
}

static bool check_kind(uint32_t node)
{
    const tree_node_t *item = tree_node(node);
    if (item->word == TREE_NONE) {
        return true;
    }
    if (ends_with(word_of(node), "Type") && part_of_typedef(node)) {
        return false;
    }
    if (item->odd != TREE_NONE) {
        say(node, REFUSE_OTHER_WORD, tree_name(item->odd));
        return false;
    }
    if (ends_with(word_of(node), "Attr")) {
        check_attribute(node);
        return false;
    }
    return check_place(node);
}

/* A name that is called, or that gives its address: its type is a function. */
static bool names_function(uint32_t node)
{
    const tree_node_t *item = tree_node(node);
    return item->kind == TREE_NAME && (item->type == TYPE_FUNCTION || strcmp(tree_name(item->text), "<builtin fn type>") == 0);
}

static void check_type(uint32_t node)
{
    const tree_node_t *item = tree_node(node);
    bool object = item->kind == TREE_VARIABLE || item->kind == TREE_PARAMETER || item->kind == TREE_FIELD;
    const char *fault = NULL;
    bool left_out = item->kind == TREE_FIELD || is(node, "ImplicitValueInitExpr");
    if ((object || is_expression(node)) && !names_function(node) && !(left_out && item->type == TYPE_FLOATING)) {
        fault = allowed_types_judge(tree_unit_of(node), item->text);
    }
    if (fault == NULL && item->kind == TREE_MEMBER && item->ref != TREE_NONE && tree_node(item->ref)->kind == TREE_FIELD) {
        fault = allowed_types_record(tree_node(item->ref)->parent);
    }
    if (fault == NULL && is(node, "UnaryExprOrTypeTraitExpr") && item->act != TREE_NONE) {
        fault = allowed_types_judge(tree_unit_of(node), item->act);
    }
    if (fault != NULL) {
        say(node, REFUSE_OTHER_TYPE, fault);
    }
}

/* `c ? &left : NULL`: each part is a pointer of the type of the whole, but for const. */
static bool same_pointer(uint32_t part)
{
    while (part != TREE_NONE && (tree_node(part)->kind == TREE_PAREN || (tree_node(part)->flags & TREE_IMPLICIT) != 0U)) {
        uint32_t inner = tree_part(part, 0U);
        bool other = strcmp(tree_name(tree_node(part)->act), "BitCast") == 0;
        if (other && !type_facts_only_adds_const(tree_node(inner)->text, tree_node(part)->text)) {
            return false;
        }
        part = inner;
    }
    return true;
}

/* `c ? left : right` with two structs is a copy of one of them, as long as nobody looks into it. */
static bool whole_struct(uint32_t node)
{
    return tree_node(node)->type == TYPE_RECORD && place_of(node) == PLACE_WHOLE;
}

static void check_choice(uint32_t node)
{
    const tree_node_t *item = tree_node(node);
    bool number = item->type >= TYPE_SMALL && item->type <= TYPE_ENUM && item->type != TYPE_FLOATING;
    bool pointer = item->type == TYPE_POINTER && same_pointer(tree_part(node, 1U)) && same_pointer(tree_part(node, 2U));
    if (!number && !pointer && !whole_struct(node)) {
        say(node, REFUSE_CHOICE, tree_name(item->text));
    }
}

/* `++count` and `count++` with a whole number that has a name of its own, a member or an element: the order check looks at the rest. */
static bool counts(uint32_t node)
{
    const tree_node_t *item = tree_node(node);
    uint32_t object = item->kind == TREE_UNARY && item->op == OP_STEP ? tree_skip_parens(tree_part(node, 0U)) : TREE_NONE;
    if (object == TREE_NONE || item->type < TYPE_SMALL || item->type > TYPE_WIDE) {
        return false;
    }
    const tree_node_t *place = tree_node(object);
    bool plain = place->kind == TREE_NAME || place->kind == TREE_MEMBER || place->kind == TREE_SUBSCRIPT;
    const char *type = tree_name(place->text);
    return plain && strstr(type, "_Bool") == NULL && strstr(type, "volatile") == NULL && strstr(type, "_Atomic") == NULL;
}

static void check_operator(uint32_t node)
{
    const tree_node_t *item = tree_node(node);
    uint32_t places = allowed_operator(tree_name(item->act), item->kind != TREE_UNARY);
    if (places == 0U) {
        say(node, REFUSE_OTHER_KIND, tree_name(item->act));
    } else if ((places & place_of(node)) == 0U && !counts(node)) {
        say(node, item->op == OP_COMMA ? REFUSE_COMMA : REFUSE_VALUE_OF_CHANGE, tree_name(item->act));
    }
}

/* A struct that is a value and no object: the result of a call, or a copy of an object. */
static bool record_value(uint32_t node)
{
    const tree_node_t *item = tree_node(node);
    return item->type == TYPE_RECORD && (item->kind == TREE_CALL || item->kind == TREE_CAST);
}

static void check_expression(uint32_t node)
{
    const tree_node_t *item = tree_node(node);
    if (item->kind == TREE_CONDITIONAL) {
        check_choice(node);
    } else if (item->kind == TREE_CAST && !allowed_conversion(tree_name(item->act))) {
        say(node, REFUSE_OTHER_CAST, tree_name(item->act));
    } else if (item->kind == TREE_BINARY || item->kind == TREE_COMPOUND_ASSIGN || item->kind == TREE_UNARY) {
        check_operator(node);
    } else if (is(node, "UnaryExprOrTypeTraitExpr") && !allowed_question(tree_name(item->name))) {
        say(node, REFUSE_OTHER_KIND, tree_name(item->name));
    }
    if (record_value(node) && place_of(node) == PLACE_PART) {
        say(node, REFUSE_STRUCT_VALUE, tree_name(item->text));
    }
}

static void check_nodes(uint32_t first, uint32_t end)
{
    for (uint32_t node = first; node < end; node++) {
        if (check_kind(node)) {
            check_type(node);
            if (is_expression(node)) {
                check_expression(node);
            }
        }
    }
}

static const fault_t *fault_of(uint32_t name)
{
    for (uint32_t index = 0U; index < g_fault_count; index++) {
        if (g_faults[index].name == name) {
            return &g_faults[index];
        }
    }
    return NULL;
}

static void add_fault(uint32_t node, promise_refusal_kind_t kind, const char *word)
{
    if (fault_of(g_declared) != NULL) {
        return;
    }
    if (g_fault_count >= (uint32_t)FAULTS_MAX) {
        g_too_many = true;
        return;
    }
    fault_t fault = {g_declared, node, kind, word};
    g_faults[g_fault_count++] = fault;
}

/* The words of a declaration; its body, if it has one, is the business of whoever reaches it. */
static void collect_function(uint32_t function)
{
    for (uint32_t part = tree_node(function)->first; part != TREE_NONE; part = tree_node(part)->next) {
        if (tree_node(part)->kind != TREE_BLOCK && tree_node(part)->kind != TREE_PARAMETER) {
            (void)check_kind(part);
        }
    }
    if (tree_node(function)->odd != TREE_NONE) {
        add_fault(function, REFUSE_OTHER_WORD, tree_name(tree_node(function)->odd));
    }
}

static void add_strange(uint32_t node, promise_refusal_kind_t kind, const char *word)
{
    fault_t fault = {TREE_NONE, node, kind, word};
    g_strange = g_strange.word == NULL ? fault : g_strange;
}

/* An enum may stand in a struct, too. */
static void collect_enums(uint32_t declaration)
{
    uint32_t end = tree_end(declaration);
    g_report = add_strange;
    for (uint32_t node = declaration; node < end; node++) {
        if (is(node, "EnumDecl")) {
            check_nodes(node, tree_end(node));
        }
    }
    g_report = add_fault;
}

static void collect_declaration(uint32_t node)
{
    const tree_node_t *item = tree_node(node);
    g_declared = item->name;
    if (item->kind == TREE_FUNCTION) {
        collect_function(node);
    } else if (item->kind == TREE_VARIABLE) {
        check_nodes(node, tree_end(node));
    } else if (allowed_kind(word_of(node)) == 0U || item->odd != TREE_NONE) {
        add_strange(node, REFUSE_OTHER_KIND, word_of(node));
    } else {
        collect_enums(node);
    }
}

/* An object whose first value names an object with a fault has the same one. */
static bool hand_on(uint32_t object)
{
    uint32_t end = tree_end(object);
    for (uint32_t node = object + 1U; node < end; node++) {
        const fault_t *fault = tree_node(node)->kind == TREE_NAME ? fault_of(tree_node(node)->name) : NULL;
        if (fault != NULL) {
            g_declared = tree_node(object)->name;
            add_fault(fault->node, fault->kind, fault->word);
            return true;
        }
    }
    return false;
}

static bool outside(uint32_t node)
{
    uint32_t both = TREE_FILE_SCOPE | TREE_USER;
    return (tree_node(node)->flags & (both | TREE_MADE)) == both;
}

static bool spread(void)
{
    uint32_t before = g_fault_count;
    for (uint32_t node = 0U; g_fault_count > 0U && node < tree_node_count(); node++) {
        if (outside(node) && tree_node(node)->kind == TREE_VARIABLE && fault_of(tree_node(node)->name) == NULL) {
            (void)hand_on(node);
        }
    }
    return g_fault_count != before;
}

bool allowed_c_collect(const char **error)
{
    allowed_types_reset();
    memset(&g_strange, 0, sizeof g_strange);
    g_fault_count = 0U;
    g_too_many = false;
    g_report = add_fault;
    for (uint32_t node = 0U; node < tree_node_count(); node++) {
        if (outside(node)) {
            collect_declaration(node);
        }
    }
    while (spread()) {
    }
    *error = g_too_many ? "too many declarations hold C that the gate does not allow" : *error;
    return !g_too_many;
}

static bool names_outside(uint32_t declaration)
{
    return (tree_node(declaration)->flags & (TREE_FILE_SCOPE | TREE_EXTERN)) != 0U;
}

static void check_names(uint32_t function, uint32_t end, bool here)
{
    for (uint32_t node = function; g_fault_count > 0U && node < end; node++) {
        const tree_node_t *item = tree_node(node);
        bool names = node == function || (item->kind == TREE_NAME && (item->ref == TREE_NONE || names_outside(item->ref)));
        const fault_t *fault = names && item->name != TREE_NONE ? fault_of(item->name) : NULL;
        if (fault != NULL) {
            g_report(here ? node : fault->node, fault->kind, fault->word);
        }
    }
}

void allowed_c_check(uint32_t function, bool here, allowed_report_t report)
{
    uint32_t end = tree_end(function);
    g_report = report;
    if (g_strange.word != NULL) {
        g_report(here ? function : g_strange.node, g_strange.kind, g_strange.word);
    }
    check_nodes(function, end);
    check_names(function, end, here);
}
