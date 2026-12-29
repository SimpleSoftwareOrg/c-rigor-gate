#include "structure_model.h"
#include "structure_types.h"

#include <stdlib.h>

struct callback_walk {
    struct structure_model *model;
    struct structure_bfs bfs;
    const struct text **types;
    size_t count;
    bool open;
};

static bool any_compatible(struct structure_model *model, const struct text *type, const struct structure_taken *taken, bool *found)
{
    *found = taken->types[0] == NULL;
    for (size_t i = 0; !*found && i < taken->type_count; i++) {
        if (!structure_type_compatible(model, type, taken->types[i], found)) {
            return false;
        }
    }
    return true;
}

static bool any_hop(struct structure_model *model, const struct structure_hops *hops, const struct structure_taken *taken, bool *found)
{
    *found = hops != NULL && hops->open;
    for (size_t i = 0; hops != NULL && !*found && i < hops->count; i++) {
        if (!any_compatible(model, hops->types[i], taken, found)) {
            return false;
        }
    }
    return true;
}

bool structure_may_reach(struct structure_model *model, const struct structure_site_entry *site, const struct structure_taken *taken, bool *reach)
{
    *reach = !model->typing.enabled || !site->typed || site->reason != NULL || (!site->pointer && taken->converted);
    if (*reach) {
        return true;
    }
    if (!any_compatible(model, site->type, taken, reach)) {
        return false;
    }
    return *reach || any_hop(model, site->hops, taken, reach);
}

static bool note_converted(struct structure_model *model)
{
    for (size_t i = 0; i < model->taken_count; i++) {
        struct structure_taken *taken = &model->taken[i];
        for (size_t j = 0; !taken->converted && j < taken->type_count; j++) {
            const struct text *reason = NULL;
            if (taken->types[j] != NULL && !structure_type_converted(model, taken->types[j], &reason)) {
                return false;
            }
            taken->converted = reason != NULL;
        }
    }
    return true;
}

static int compare_type_places(const void *left, const void *right)
{
    return text_compare(**(const struct text *const *)left, **(const struct text *const *)right);
}

static void keep_each_once(struct callback_walk *walk)
{
    size_t kept = 0;
    qsort(walk->types, walk->count, sizeof(const struct text *), compare_type_places);
    for (size_t i = 0; i < walk->count; i++) {
        if (kept == 0 || !text_equal(*walk->types[kept - 1], *walk->types[i])) {
            walk->types[kept++] = walk->types[i];
        }
    }
    walk->count = kept;
}

static void note_pointer_sites(struct callback_walk *walk, size_t node)
{
    for (size_t i = 0; i < walk->model->sites[node].count; i++) {
        const struct structure_site_entry *site = &walk->model->sites[node].items[i];
        walk->open = walk->open || (site->pointer && site->reason != NULL);
        if (site->pointer && site->reason == NULL) {
            walk->types[walk->count++] = site->type;
        }
    }
}

static bool walk_handed(struct callback_walk *walk, const struct text *type)
{
    walk->count = 0;
    walk->open = false;
    for (size_t i = 0; !walk->open && i < walk->model->taken_count; i++) {
        bool handed = false;
        if (!any_compatible(walk->model, type, &walk->model->taken[i], &handed)) {
            return false;
        }
        if (!handed) {
            continue;
        }
        structure_bfs_run(walk->model, &walk->bfs, walk->model->taken[i].node);
        for (size_t j = 0; j < walk->bfs.count; j++) {
            note_pointer_sites(walk, walk->bfs.queue[j]);
        }
        keep_each_once(walk);
    }
    return true;
}

static struct structure_hops *kept_hops(const struct callback_walk *walk)
{
    struct arena *arena = walk->model->arena;
    struct structure_hops *hops = arena_allocate(arena, sizeof *hops);
    hops->open = walk->open;
    hops->count = walk->count;
    hops->types = arena_allocate(arena, (walk->count + 1) * sizeof *hops->types);
    for (size_t i = 0; i < walk->count; i++) {
        hops->types[i] = walk->types[i];
    }
    return hops;
}

static size_t callback_places(const struct structure_model *model, struct structure_site_entry ***callbacks, size_t *pointers)
{
    size_t total = 0;
    size_t count = 0;
    for (size_t i = 0; i < model->node_count; i++) {
        total += model->sites[i].count;
    }
    *callbacks = arena_allocate(model->arena, (total + 1) * sizeof **callbacks);
    for (size_t i = 0; i < model->node_count; i++) {
        for (size_t j = 0; j < model->sites[i].count; j++) {
            if (model->sites[i].items[j].typed && !model->sites[i].items[j].pointer && model->sites[i].items[j].reason == NULL) {
                (*callbacks)[count++] = &model->sites[i].items[j];
            }
        }
    }
    *pointers = total;
    return count;
}

static int compare_callbacks(const void *left, const void *right)
{
    return text_compare(*(*(struct structure_site_entry *const *)left)->type, *(*(struct structure_site_entry *const *)right)->type);
}

bool structure_build_callbacks(struct structure_model *model)
{
    struct structure_site_entry **callbacks = NULL;
    size_t pointers = 0;
    size_t count = model->typing.enabled ? callback_places(model, &callbacks, &pointers) : 0;
    if (count == 0) {
        return true;
    }
    struct callback_walk walk = {.model = model, .types = arena_allocate(model->arena, (pointers * 2 + 1) * sizeof(const struct text *))};
    structure_bfs_start(model->arena, model->node_count, &walk.bfs);
    qsort(callbacks, count, sizeof(struct structure_site_entry *), compare_callbacks);
    for (size_t i = 0; i < count; i++) {
        bool again = i > 0 && compare_callbacks(&callbacks[i - 1], &callbacks[i]) == 0;
        if (!again && !walk_handed(&walk, callbacks[i]->type)) {
            return false;
        }
        callbacks[i]->hops = again ? callbacks[i - 1]->hops : kept_hops(&walk);
    }
    return note_converted(model);
}
