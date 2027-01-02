#include "objects.h"

#include <string.h>

enum { LINK_SLOTS = 1U << 18 };

typedef struct {
    uint32_t name;
    uint32_t unit;
    uint32_t value;
    bool function;
} link_t;

static link_t g_links[LINK_SLOTS];
static uint32_t g_link_count;

void linkage_reset(void)
{
    memset(g_links, 0, sizeof g_links);
    g_link_count = 0U;
}

uint32_t *linkage_slot(uint32_t name, uint32_t unit, bool function)
{
    uint32_t hash = (name * 2654435761U) ^ ((unit + 1U) * 40503U) ^ (function ? 0x5bd1e995U : 0U);
    uint32_t slot = (hash ^ (hash >> 15U)) & ((uint32_t)LINK_SLOTS - 1U);
    while (g_links[slot].name != 0U) {
        const link_t *known = &g_links[slot];
        if (known->name == name && known->unit == unit && known->function == function) {
            return &g_links[slot].value;
        }
        slot = (slot + 1U) & ((uint32_t)LINK_SLOTS - 1U);
    }
    if (g_link_count * 2U >= (uint32_t)LINK_SLOTS) {
        return NULL;
    }
    g_link_count++;
    g_links[slot].name = name;
    g_links[slot].unit = unit;
    g_links[slot].function = function;
    g_links[slot].value = TREE_NONE;
    return &g_links[slot].value;
}
