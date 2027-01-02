#include "structure_handed.h"

#include "structure_opened.h"

#include <string.h>

struct gathering {
    struct structure_model *model;
    struct structure_handed *handed;
    size_t module;
    size_t room;
    bool *used;
    struct structure_opened opened;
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
    if (structure_site_opened(&work->opened, site)) {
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

static void gather_module(struct gathering *work, const struct structure *structure)
{
    for (size_t i = 0; i < structure->unit_count; i++) {
        const struct structure_unit *unit = &structure->units[i];
        take_refs(work, &unit->refs);
        for (size_t j = 0; j < unit->function_count; j++) {
            take_refs(work, &unit->functions[j].refs);
        }
    }
}

static void hand_out_unused(struct gathering *work)
{
    const struct structure_model *model = work->model;
    for (size_t i = 0; i < model->graph.starts[model->node_count]; i++) {
        work->used[model->graph.edges[i]] = true;
    }
    for (size_t i = 0; i < model->node_count; i++) {
        struct text key = model->nodes[i].func->key;
        bool unused = !work->used[i] && !text_starts_with(key, text_of("static:"));
        if (unused || text_set_has(&work->opened.functions, key)) {
            hand_out(work->handed, i);
        }
    }
}

void structure_handed_collect(struct structure_model *model, struct structure_handed *handed)
{
    struct gathering work = {.model = model, .handed = handed};
    size_t count = model->node_count + 1;
    memset(handed, 0, sizeof *handed);
    handed->outside_nodes = arena_allocate(model->arena, count * sizeof *handed->outside_nodes);
    handed->outside = arena_allocate(model->arena, count * sizeof *handed->outside);
    work.used = arena_allocate(model->arena, count * sizeof *work.used);
    memset(handed->outside, 0, count * sizeof *handed->outside);
    memset(work.used, 0, count * sizeof *work.used);
    structure_opened_collect(model, &work.opened);
    for (work.module = 0; work.module < model->graded_count; work.module++) {
        gather_module(&work, model->graded[work.module]);
    }
    hand_out_unused(&work);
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
