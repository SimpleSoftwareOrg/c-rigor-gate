#include "structure_handed.h"

#include <string.h>

struct gathering {
    struct structure_model *model;
    struct structure_handed *handed;
    size_t module;
    size_t room;
    bool *used;
    const struct structure_site **passed_on;
    size_t passed_count;
    size_t passed_room;
};

static void *grown(struct arena *arena, void *items, size_t size, size_t *room)
{
    size_t wanted = *room * 2 + 64;
    void *fresh = arena_allocate(arena, wanted * size);
    if (*room > 0) {
        memcpy(fresh, items, *room * size);
    }
    *room = wanted;
    return fresh;
}

static void hand_out(struct structure_handed *handed, size_t node)
{
    if (!handed->outside[node]) {
        handed->outside[node] = true;
        handed->outside_nodes[handed->outside_count++] = node;
    }
}

static void take(struct gathering *work, const struct structure_site *site, size_t node)
{
    struct structure_handed *handed = work->handed;
    struct arena *arena = work->model->arena;
    const struct text *own = work->model->nodes[node].func->type;
    const struct text **types = arena_allocate(arena, 2 * sizeof *types);
    types[0] = own == NULL ? NULL : site->type;
    types[1] = own == NULL ? site->type : own;
    struct structure_taken entry = {work->module, node, types, 2, false};
    if (handed->taken_count == work->room) {
        handed->taken = grown(arena, handed->taken, sizeof *handed->taken, &work->room);
    }
    handed->taken[handed->taken_count++] = entry;
    work->used[node] = true;
    if (!site->kept) {
        hand_out(handed, node);
    }
}

static void take_refs(struct gathering *work, const struct structure_sites *refs)
{
    for (size_t i = 0; i < refs->count; i++) {
        struct structure_resolved resolved = structure_resolve(work->model, refs->items[i].target, work->module);
        for (size_t j = 0; j < resolved.count; j++) {
            take(work, &refs->items[i], structure_resolved_at(&resolved, j));
        }
    }
}

static bool same_type(const struct text *left, const struct text *right)
{
    return left == NULL || right == NULL ? left == right : text_equal(*left, *right);
}

static void pass_on(struct gathering *work, const struct structure_site *site)
{
    for (size_t i = 0; i < work->passed_count; i++) {
        if (same_type(work->passed_on[i]->type, site->type)) {
            return;
        }
    }
    if (work->passed_count == work->passed_room) {
        work->passed_on = grown(work->model->arena, work->passed_on, sizeof *work->passed_on, &work->passed_room);
    }
    work->passed_on[work->passed_count++] = site;
}

static void pass_all_on(struct gathering *work, const struct structure_sites *sites)
{
    for (size_t i = 0; i < sites->count; i++) {
        pass_on(work, &sites->items[i]);
    }
}

static void gather_module(struct gathering *work, const struct structure *structure)
{
    for (size_t i = 0; i < structure->unit_count; i++) {
        const struct structure_unit *unit = &structure->units[i];
        take_refs(work, &unit->refs);
        for (size_t j = 0; j < unit->function_count; j++) {
            take_refs(work, &unit->functions[j].refs);
            pass_all_on(work, &unit->functions[j].handed_on);
        }
    }
}

static bool hand_out_by_type(struct gathering *work)
{
    struct structure_handed *handed = work->handed;
    for (size_t i = 0; i < handed->taken_count; i++) {
        for (size_t j = 0; j < work->passed_count && !handed->outside[handed->taken[i].node]; j++) {
            const struct structure_site *site = work->passed_on[j];
            struct structure_site_entry entry = {site->file, site->line, text_of("pointer"), site->type, true, NULL};
            bool reach = false;
            if (!structure_may_reach(work->model, &entry, &handed->taken[i], &reach)) {
                return false;
            }
            if (reach) {
                hand_out(handed, handed->taken[i].node);
            }
        }
    }
    return true;
}

static void hand_out_unused(struct gathering *work)
{
    const struct structure_model *model = work->model;
    for (size_t i = 0; i < model->graph.starts[model->node_count]; i++) {
        work->used[model->graph.edges[i]] = true;
    }
    for (size_t i = 0; i < model->node_count; i++) {
        if (!work->used[i] && !text_starts_with(model->nodes[i].func->key, text_of("static:"))) {
            hand_out(work->handed, i);
        }
    }
}

bool structure_handed_collect(struct structure_model *model, struct structure_handed *handed)
{
    struct gathering work = {.model = model, .handed = handed};
    size_t count = model->node_count + 1;
    memset(handed, 0, sizeof *handed);
    handed->outside_nodes = arena_allocate(model->arena, count * sizeof *handed->outside_nodes);
    handed->outside = arena_allocate(model->arena, count * sizeof *handed->outside);
    work.used = arena_allocate(model->arena, count * sizeof *work.used);
    memset(handed->outside, 0, count * sizeof *handed->outside);
    memset(work.used, 0, count * sizeof *work.used);
    for (work.module = 0; work.module < model->graded_count; work.module++) {
        gather_module(&work, model->graded[work.module]);
    }
    hand_out_unused(&work);
    return hand_out_by_type(&work);
}

const struct structure_call *structure_outside_call(const struct structure_model *model, size_t node)
{
    const struct structure_node *entry = &model->nodes[node];
    for (size_t i = 0; i < entry->func->call_count; i++) {
        bool inside = false;
        for (size_t j = 0; j < entry->module_count; j++) {
            inside = inside || structure_resolve(model, entry->func->calls[i].target, entry->modules[j]).count > 0;
        }
        if (!inside) {
            return &entry->func->calls[i];
        }
    }
    return NULL;
}
