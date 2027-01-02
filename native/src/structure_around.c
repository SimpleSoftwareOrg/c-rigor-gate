#include "structure_around.h"

struct pointer_group {
    const struct text *type;
    size_t *targets;
    size_t count;
    size_t stamp;
};

struct structure_around {
    struct structure_model *model;
    struct structure_bfs bfs;
    size_t *first_site;
    size_t *group_of_site;
    struct pointer_group *groups;
    size_t group_count;
};

static size_t group_index(struct structure_around *around, const struct text *type)
{
    size_t index = 0;
    while (index < around->group_count) {
        const struct text *known = around->groups[index].type;
        bool same = known == NULL || type == NULL ? known == type : text_equal(*known, *type);
        if (same) {
            return index;
        }
        index++;
    }
    struct pointer_group fresh = {type, NULL, 0, 0};
    around->groups[around->group_count++] = fresh;
    return index;
}

static bool fill_group(struct structure_around *around, struct pointer_group *group, const struct structure_site_entry *site)
{
    struct structure_model *model = around->model;
    group->targets = arena_allocate(model->arena, (model->taken_count + 1) * sizeof *group->targets);
    for (size_t i = 0; i < model->taken_count; i++) {
        bool reach = false;
        if (!structure_may_reach(model, site, &model->taken[i], &reach)) {
            return false;
        }
        if (reach) {
            group->targets[group->count++] = model->taken[i].node;
        }
    }
    return true;
}

static bool group_sites(struct structure_around *around, size_t node, size_t *count)
{
    const struct structure_model *model = around->model;
    around->first_site[node] = *count;
    for (size_t i = 0; i < model->sites[node].count; i++) {
        const struct structure_site_entry *site = &model->sites[node].items[i];
        bool typed = model->typing.enabled && site->pointer && site->reason == NULL;
        struct pointer_group *group = &around->groups[group_index(around, typed ? site->type : NULL)];
        if (group->targets == NULL && !fill_group(around, group, site)) {
            return false;
        }
        around->group_of_site[(*count)++] = (size_t)(group - around->groups);
    }
    return true;
}

struct structure_around *structure_around_build(struct structure_model *model)
{
    size_t sites = 0;
    for (size_t i = 0; i < model->node_count; i++) {
        sites += model->sites[i].count;
    }
    struct structure_around *around = arena_allocate(model->arena, sizeof *around);
    around->model = model;
    around->first_site = arena_allocate(model->arena, (model->node_count + 1) * sizeof *around->first_site);
    around->group_of_site = arena_allocate(model->arena, (sites + 1) * sizeof *around->group_of_site);
    around->groups = arena_allocate(model->arena, (sites + 1) * sizeof *around->groups);
    around->group_count = 0;
    structure_bfs_start(model->arena, model->node_count, &around->bfs);
    size_t count = 0;
    for (size_t i = 0; i < model->node_count; i++) {
        if (!group_sites(around, i, &count)) {
            return NULL;
        }
    }
    return around;
}

static bool group_has(const struct pointer_group *group, size_t node)
{
    for (size_t i = 0; i < group->count; i++) {
        if (group->targets[i] == node) {
            return true;
        }
    }
    return false;
}

static bool starts_thread(const struct structure_function *func)
{
    for (size_t i = 0; i < func->call_count; i++) {
        if (text_equal(func->calls[i].target, text_of("pthread_create"))) {
            return true;
        }
    }
    return false;
}

static bool reaches_thread(const struct structure_model *model, const struct structure_bfs *direct)
{
    for (size_t i = 0; i < direct->count; i++) {
        if (starts_thread(model->nodes[direct->queue[i]].func)) {
            return true;
        }
    }
    return false;
}

static bool pointers_reach(struct structure_around *around, size_t node, size_t start)
{
    for (size_t i = 0; i < around->model->sites[node].count; i++) {
        struct pointer_group *group = &around->groups[around->group_of_site[around->first_site[node] + i]];
        if (group->stamp == around->bfs.stamp) {
            continue;
        }
        group->stamp = around->bfs.stamp;
        if (group_has(group, start)) {
            return true;
        }
        for (size_t j = 0; j < group->count; j++) {
            structure_bfs_visit(&around->bfs, group->targets[j], node);
        }
    }
    return false;
}

static bool calls_directly(const struct structure_model *model, size_t caller, size_t callee)
{
    for (size_t i = model->graph.starts[caller]; i < model->graph.starts[caller + 1]; i++) {
        if (model->graph.edges[i] == callee) {
            return true;
        }
    }
    return false;
}

static void add_sites(const struct structure_around *around, size_t caller, size_t callee, struct json_value *texts)
{
    struct structure_model *model = around->model;
    for (size_t i = 0; i < model->sites[caller].count; i++) {
        if (group_has(&around->groups[around->group_of_site[around->first_site[caller] + i]], callee)) {
            json_append(model->arena, texts, json_string(model->arena, structure_site_text(model->arena, &model->sites[caller].items[i])));
        }
    }
}

static void turn_round(struct json_value *array)
{
    for (size_t i = 0; i + 1 < array->count - i; i++) {
        struct json_value *kept = array->items[i];
        array->items[i] = array->items[array->count - 1 - i];
        array->items[array->count - 1 - i] = kept;
    }
}

static void around_finding(const struct structure_around *around, const struct structure_taken *taken, size_t last)
{
    struct structure_model *model = around->model;
    struct json_value *sites = json_new(model->arena, JSON_ARRAY);
    struct json_value *through = json_new(model->arena, JSON_ARRAY);
    add_sites(around, last, taken->node, sites);
    for (size_t node = last; node != taken->node; node = around->bfs.previous[node]) {
        size_t caller = around->bfs.previous[node];
        if (!calls_directly(model, caller, node)) {
            add_sites(around, caller, node, through);
        }
    }
    turn_round(through);
    struct structure_reach reach = {taken->module, taken->node, last, sites, through};
    structure_reach_finding(model, &around->bfs, &reach);
}

void structure_around_finding(struct structure_around *around, const struct structure_bfs *direct, const struct structure_taken *taken)
{
    if (!reaches_thread(around->model, direct)) {
        return;
    }
    struct structure_bfs *bfs = &around->bfs;
    structure_bfs_from(bfs, taken->node);
    for (size_t head = 0; head < bfs->count; head++) {
        size_t node = bfs->queue[head];
        if (pointers_reach(around, node, taken->node)) {
            around_finding(around, taken, node);
            return;
        }
        structure_bfs_calls(around->model, bfs, node);
    }
}
