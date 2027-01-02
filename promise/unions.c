#include "unions.h"

#include "objects.h"
#include "tree.h"
#include "type_facts.h"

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

/* A list for a union gives a value to one member. The bytes behind that member have none. */
bool unions_leave_tail(uint32_t node)
{
    if (tree_node(node)->kind != TREE_INIT_LIST || !union_member(node)) {
        return false;
    }
    uint32_t field = tree_node(node)->ref;
    type_facts_t member = type_facts_object(field);
    type_facts_t whole = type_facts_record(tree_unit_of(field), tree_node(field)->parent);
    return member.unclear || whole.unclear || member.size != whole.size;
}
