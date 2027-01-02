#include "effects.h"

#include "objects.h"

effect_item_t effect_plain(uint32_t object)
{
    effect_item_t item = {object, TREE_NONE, TREE_NONE, false};
    return item;
}

static bool covers(const effect_item_t *wide, const effect_item_t *item)
{
    if (wide->object != item->object || wide->called != item->called) {
        return false;
    }
    return wide->member == TREE_NONE || (wide->via == item->via && wide->member == item->member);
}

/* A long list becomes a short one that says more: everything but the variables of this one call. */
static void shorten(effect_set_t *set)
{
    effect_set_t all = *set;
    set->count = 0U;
    for (uint32_t idx = 0U; idx < all.count; idx++) {
        effect_item_t item = all.items[idx];
        if (!object_automatic(item.object) && item.object != OBJECT_EVERY) {
            bool called = item.called;
            item = effect_plain(OBJECT_WORLD);
            item.called = called;
        }
        effect_add(set, item);
    }
}

void effect_add(effect_set_t *set, effect_item_t item)
{
    if (object_constant(item.object)) {
        return;
    }
    for (uint32_t idx = 0U; idx < set->count; idx++) {
        if (covers(&set->items[idx], &item)) {
            return;
        }
    }
    if (set->count >= (uint32_t)EFFECT_MAX) {
        shorten(set);
    }
    if (set->count >= (uint32_t)EFFECT_MAX) {
        set->count = 1U;
        set->items[0] = effect_plain(OBJECT_EVERY);
        return;
    }
    set->items[set->count++] = item;
}

void effect_join(effect_set_t *set, const effect_set_t *more)
{
    for (uint32_t idx = 0U; idx < more->count; idx++) {
        effect_add(set, more->items[idx]);
    }
}

static bool items_meet(const effect_item_t *left, const effect_item_t *right)
{
    if (!objects_may_meet(left->object, right->object)) {
        return false;
    }
    bool known = left->via != TREE_NONE && left->via == right->via && left->member != TREE_NONE && right->member != TREE_NONE;
    return !known || left->member == right->member;
}

bool effect_sets_meet(const effect_set_t *left, const effect_set_t *right, bool direct_only)
{
    for (uint32_t one = 0U; one < left->count; one++) {
        for (uint32_t two = 0U; two < right->count; two++) {
            bool counted = !direct_only || !right->items[two].called || right->items[two].object == OBJECT_EVERY;
            if (counted && items_meet(&left->items[one], &right->items[two])) {
                return true;
            }
        }
    }
    return false;
}

bool effects_conflict(const effects_t *left, const effects_t *right)
{
    return effect_sets_meet(&left->writes, &right->reads, false) || effect_sets_meet(&left->reads, &right->writes, false) ||
           effect_sets_meet(&left->writes, &right->writes, false);
}
