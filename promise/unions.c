#include "unions.h"

#include "objects.h"
#include "tree.h"
#include "type_facts.h"

enum { STARTS_MAX = 1U << 12 };

/* A member that a const object starts with, and that leaves bytes of the union behind it. */
typedef struct {
    uint64_t owner;
    uint64_t size;
    uint32_t field;
    uint32_t node;
} start_t;

static start_t g_starts[STARTS_MAX];
static uint32_t g_start_count;
static bool g_too_many;

void unions_reset(void)
{
    g_start_count = 0U;
    g_too_many = false;
}

static bool is_union(uint32_t node)
{
    return tree_node(node)->kind == TREE_RECORD && (tree_node(node)->flags & TREE_UNION) != 0U;
}

static bool one_choice(uint32_t record)
{
    uint32_t members = 0U;
    bool parts = false;
    for (uint32_t child = tree_node(record)->first; child != TREE_NONE; child = tree_node(child)->next) {
        const tree_node_t *item = tree_node(child);
        members += item->kind == TREE_FIELD ? 1U : 0U;
        parts = parts || (item->kind == TREE_FIELD && (item->type == TYPE_RECORD || item->type == TYPE_ARRAY));
    }
    return members == 1U && parts;
}

void unions_check_types(views_report_t report)
{
    for (uint32_t node = 0U; node < tree_node_count(); node++) {
        if (!is_union(node)) {
            continue;
        }
        if (type_facts_record(tree_unit_of(node), node).uneven) {
            report(node, REFUSE_UNEVEN_UNION, "");
        } else if (one_choice(node)) {
            report(node, REFUSE_ONE_CHOICE, "");
        }
    }
}

static bool union_member(uint32_t node)
{
    uint32_t field = tree_node(node)->ref;
    return field != TREE_NONE && tree_node(field)->kind == TREE_FIELD && is_union(tree_node(field)->parent);
}

static uint64_t owner_of(uint32_t field)
{
    return type_facts_record(tree_unit_of(field), tree_node(field)->parent).key;
}

static void add_start(uint32_t list)
{
    uint32_t field = tree_node(list)->ref;
    for (uint32_t idx = 0U; idx < g_start_count; idx++) {
        if (g_starts[idx].field == field) {
            return;
        }
    }
    if (g_start_count >= (uint32_t)STARTS_MAX) {
        g_too_many = true;
        return;
    }
    start_t start = {owner_of(field), type_facts_object(field).size, field, list};
    g_starts[g_start_count++] = start;
}

void unions_check_start(uint32_t variable)
{
    bool fixed = (tree_node(variable)->flags & TREE_CONST) != 0U;
    uint32_t end = tree_end(variable);
    for (uint32_t node = variable + 1U; node < end; node++) {
        fixed = fixed || tree_node(node)->kind == TREE_COMPOUND_LITERAL;
        if (fixed && tree_node(node)->kind == TREE_INIT_LIST && union_member(node)) {
            add_start(node);
        }
    }
}

/* The union is used with another member, and that one may reach behind the first one. */
static void check_use(uint32_t node, views_report_t report)
{
    uint32_t field = tree_node(node)->ref;
    type_facts_t used = type_facts_object(field);
    uint64_t owner = owner_of(field);
    for (uint32_t idx = 0U; idx < g_start_count; idx++) {
        const start_t *start = &g_starts[idx];
        if (start->owner == owner && (used.unclear || used.size > start->size)) {
            report(start->node, REFUSE_UNION_TAIL, "");
            return;
        }
    }
}

bool unions_finish(views_report_t report, const char **error)
{
    for (uint32_t node = 0U; g_start_count > 0U && node < tree_node_count(); node++) {
        if (tree_node(node)->kind == TREE_MEMBER && union_member(node)) {
            check_use(node, report);
        }
    }
    *error = g_too_many ? "the const objects of the text start with too many members of unions" : *error;
    return !g_too_many;
}
