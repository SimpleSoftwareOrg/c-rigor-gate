#include "overruns.h"

#include "objects.h"
#include "tree.h"

enum { ENTRIES_MAX = 1U << 12 };

/* The type of a member whose address goes on, inside the record `owner`. */
typedef struct {
    uint64_t member;
    uint64_t owner;
    uint32_t node;
    bool mixed;
} handed_t;

typedef struct {
    uint64_t key;
    uint32_t parent;
    bool moves;
} group_t;

static handed_t g_handed[ENTRIES_MAX];
static uint32_t g_handed_count;
static group_t g_groups[ENTRIES_MAX];
static uint32_t g_group_count;
static bool g_too_many;

void overruns_reset(void)
{
    g_handed_count = 0U;
    g_group_count = 0U;
    g_too_many = false;
}

static uint32_t group_of(uint64_t key)
{
    uint32_t slot = 0U;
    while (slot < g_group_count && g_groups[slot].key != key) {
        slot++;
    }
    if (slot == (uint32_t)ENTRIES_MAX) {
        g_too_many = true;
        return 0U;
    }
    if (slot == g_group_count) {
        group_t fresh = {key, slot, false};
        g_groups[g_group_count++] = fresh;
    }
    while (g_groups[slot].parent != slot) {
        slot = g_groups[slot].parent;
    }
    return slot;
}

void overruns_join(uint64_t left, uint64_t right)
{
    uint32_t first = group_of(left);
    uint32_t second = group_of(right);
    g_groups[second].parent = first;
    g_groups[first].moves = g_groups[first].moves || g_groups[second].moves;
}

void overruns_move(uint64_t key)
{
    g_groups[group_of(key)].moves = true;
}

static uint32_t without_index(uint32_t node)
{
    node = tree_skip_parens(node);
    while (node != TREE_NONE && tree_node(node)->kind == TREE_SUBSCRIPT) {
        uint32_t base = tree_skip_parens(tree_part(node, 0U));
        if (base == TREE_NONE || tree_node(base)->cast != CAST_DECAY) {
            return TREE_NONE;
        }
        node = tree_skip_parens(tree_part(base, 0U));
    }
    return node;
}

uint32_t overruns_member(uint32_t node)
{
    node = tree_skip_parens(node);
    if (node == TREE_NONE) {
        return TREE_NONE;
    }
    const tree_node_t *item = tree_node(node);
    bool address = item->kind == TREE_UNARY && item->op == OP_ADDRESS;
    if (!address && (item->kind != TREE_CAST || item->cast != CAST_DECAY)) {
        return TREE_NONE;
    }
    uint32_t inner = without_index(tree_part(node, 0U));
    return inner != TREE_NONE && tree_node(inner)->kind == TREE_MEMBER ? inner : TREE_NONE;
}

/* `outer.inner.cells` lies in the record of `outer`; an arrow leads to an object that may itself lie in another one. */
static uint32_t outermost(uint32_t member)
{
    for (;;) {
        uint32_t base = without_index(tree_part(member, 0U));
        if ((tree_node(member)->flags & TREE_ARROW) != 0U || base == TREE_NONE || tree_node(base)->kind != TREE_MEMBER) {
            return tree_part(member, 0U);
        }
        member = base;
    }
}

void overruns_hand_out(uint32_t node, uint32_t member)
{
    uint32_t base = outermost(member);
    uint32_t unit = tree_unit_of(node);
    bool pointer = tree_node(base)->type == TYPE_POINTER;
    type_facts_t owner = pointer ? type_facts_pointee(unit, tree_node(base)->text) : type_facts_of(unit, tree_node(base)->text);
    handed_t handed = {type_facts_pointee(unit, tree_node(node)->text).key, owner.key, node, type_facts_open(&owner)};
    if (g_handed_count >= (uint32_t)ENTRIES_MAX) {
        g_too_many = true;
        return;
    }
    g_handed[g_handed_count++] = handed;
}

/* A plain record inside a mixed one: its last member leads into the mixed one. */
static bool spread_once(void)
{
    bool changed = false;
    for (uint32_t outer = 0U; outer < g_handed_count; outer++) {
        for (uint32_t inner = 0U; g_handed[outer].mixed && inner < g_handed_count; inner++) {
            if (!g_handed[inner].mixed && group_of(g_handed[inner].owner) == group_of(g_handed[outer].member)) {
                g_handed[inner].mixed = true;
                changed = true;
            }
        }
    }
    return changed;
}

bool overruns_finish(views_report_t report, const char **error)
{
    while (spread_once()) {
    }
    for (uint32_t idx = 0U; idx < g_handed_count; idx++) {
        if (g_handed[idx].mixed && g_groups[group_of(g_handed[idx].member)].moves) {
            report(g_handed[idx].node, REFUSE_OVERRUN, NULL);
        }
    }
    *error = g_too_many ? "too many types of memory for the checks of members" : NULL;
    return !g_too_many;
}
