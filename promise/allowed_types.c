#include "allowed_types.h"

#include "allowed_list.h"
#include "tree.h"
#include "type_facts.h"

#include <string.h>

enum { SLOTS = 1U << 16, DEPTH_MAX = 24, RECORDS = 1U << 30 };

typedef struct {
    uint32_t unit;
    uint32_t text;
    uint32_t fault;
    bool used;
} slot_t;

static slot_t g_slots[SLOTS];
static uint32_t g_slot_count;

static const char *judge(uint32_t unit, uint32_t type_text, uint32_t depth);

void allowed_types_reset(void)
{
    memset(g_slots, 0, sizeof g_slots);
    g_slot_count = 0U;
}

static slot_t *find_slot(uint32_t unit, uint32_t type_text)
{
    uint32_t slot = (type_text * 2654435761U ^ unit * 40503U) & ((uint32_t)SLOTS - 1U);
    while (g_slots[slot].used && (g_slots[slot].unit != unit || g_slots[slot].text != type_text)) {
        slot = (slot + 1U) & ((uint32_t)SLOTS - 1U);
    }
    return &g_slots[slot];
}

static bool nameless(const char *word)
{
    return strstr(word, "(unnamed") != NULL || strstr(word, "(anonymous") != NULL;
}

/* The members of a struct stand in it at once, so each of them counts. A member without a name is a struct right before it. */
static const char *judge_record(uint32_t unit, uint32_t record, uint32_t depth)
{
    for (uint32_t part = tree_node(record)->first; part != TREE_NONE; part = tree_node(part)->next) {
        const tree_node_t *item = tree_node(part);
        const char *fault = NULL;
        if (item->odd != TREE_NONE) {
            fault = tree_name(item->odd);
        } else if (item->kind == TREE_RECORD) {
            fault = judge_record(unit, part, depth + 1U);
        } else if (item->kind == TREE_FIELD && !nameless(tree_name(item->text))) {
            fault = item->type == TYPE_FLOATING ? NULL : judge(unit, item->text, depth + 1U);
        } else if (allowed_kind(tree_name(item->word)) == 0U && !allowed_attribute(tree_name(item->word))) {
            fault = tree_name(item->word);
        }
        if (fault != NULL) {
            return fault;
        }
    }
    return NULL;
}

static bool tagged(const char *word)
{
    return strncmp(word, "struct ", 7U) == 0 || strncmp(word, "union ", 6U) == 0;
}

static const char *judge_root(uint32_t unit, const type_root_t *root, uint32_t type_text, uint32_t depth)
{
    if (root->endless && !root->pointed) {
        return tree_name(type_text);
    }
    if (root->record != TREE_NONE) {
        return root->pointed ? NULL : judge_record(unit, root->record, depth);
    }
    bool known = root->function || root->choice || allowed_plain_type(root->word) || (root->pointed && tagged(root->word)) || nameless(root->word);
    return known ? NULL : tree_name(type_text);
}

static const char *judge(uint32_t unit, uint32_t type_text, uint32_t depth)
{
    type_root_t root;
    if (depth > (uint32_t)DEPTH_MAX || !type_facts_root(unit, type_text, &root)) {
        return tree_name(type_text);
    }
    return judge_root(unit, &root, type_text, depth);
}

/* A table that is full costs time only. */
static const char *keep(slot_t *slot, uint32_t unit, uint32_t text, const char *fault)
{
    if (g_slot_count * 2U < (uint32_t)SLOTS) {
        slot_t fresh = {unit, text, fault == NULL ? TREE_NONE : tree_name_find(fault), true};
        *slot = fresh;
        g_slot_count++;
    }
    return fault;
}

const char *allowed_types_judge(uint32_t unit, uint32_t type_text)
{
    slot_t *slot = find_slot(unit, type_text);
    if (slot->used) {
        return slot->fault == TREE_NONE ? NULL : tree_name(slot->fault);
    }
    return keep(slot, unit, type_text, judge(unit, type_text, 0U));
}

const char *allowed_types_record(uint32_t record)
{
    slot_t *slot = find_slot((uint32_t)RECORDS, record);
    if (slot->used) {
        return slot->fault == TREE_NONE ? NULL : tree_name(slot->fault);
    }
    return keep(slot, (uint32_t)RECORDS, record, judge_record(tree_unit_of(record), record, 0U));
}
