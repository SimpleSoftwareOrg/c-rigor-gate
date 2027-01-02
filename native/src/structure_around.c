#include "structure_around.h"
#include "structure_handed.h"

#include "buffer.h"

struct pointer_group {
    const struct text *type;
    const struct structure_site_entry *site;
    size_t *targets;
    size_t count;
    size_t stamp;
};

struct structure_around {
    struct structure_model *model;
    struct structure_handed handed;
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
    struct pointer_group fresh = {type, NULL, NULL, 0, 0};
    around->groups[around->group_count++] = fresh;
    return index;
}

static bool fill_group(struct structure_around *around, struct pointer_group *group)
{
    struct structure_model *model = around->model;
    const struct structure_handed *handed = &around->handed;
    if (group->targets != NULL) {
        return true;
    }
    group->targets = arena_allocate(model->arena, (handed->taken_count + 1) * sizeof *group->targets);
    for (size_t i = 0; i < handed->taken_count; i++) {
        bool reach = false;
        if (!structure_may_reach(model, group->site, &handed->taken[i], &reach)) {
            return false;
        }
        if (reach) {
            group->targets[group->count++] = handed->taken[i].node;
        }
    }
    return true;
}

static void group_sites(struct structure_around *around, size_t node, size_t *count)
{
    const struct structure_model *model = around->model;
    around->first_site[node] = *count;
    for (size_t i = 0; i < model->sites[node].count; i++) {
        const struct structure_site_entry *site = &model->sites[node].items[i];
        bool typed = model->typing.enabled && site->pointer && site->reason == NULL;
        size_t index = group_index(around, typed ? site->type : NULL);
        around->groups[index].site = site;
        around->group_of_site[(*count)++] = index;
    }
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
    structure_handed_collect(model, &around->handed);
    structure_bfs_start(model->arena, model->node_count, &around->bfs);
    size_t count = 0;
    for (size_t i = 0; i < model->node_count; i++) {
        group_sites(around, i, &count);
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

static bool pointers_reach(struct structure_around *around, size_t node, size_t start, bool *reach)
{
    for (size_t i = 0; i < around->model->sites[node].count; i++) {
        struct pointer_group *group = &around->groups[around->group_of_site[around->first_site[node] + i]];
        if (group->stamp == around->bfs.stamp) {
            continue;
        }
        group->stamp = around->bfs.stamp;
        if (!fill_group(around, group)) {
            return false;
        }
        if (group_has(group, start)) {
            *reach = true;
            return true;
        }
        for (size_t j = 0; j < group->count; j++) {
            structure_bfs_visit(&around->bfs, group->targets[j], node);
        }
    }
    return true;
}

static bool passed_to(const struct structure_around *around, const struct structure_vendor *vendor, size_t node)
{
    for (size_t i = 0; i < around->handed.passed_count; i++) {
        if (around->handed.passed[i].node == node && text_equal(around->handed.passed[i].lib, vendor->lib)) {
            return true;
        }
    }
    return false;
}

static bool libraries_reach(struct structure_around *around, size_t node, size_t start)
{
    const struct structure_function *func = around->model->nodes[node].func;
    for (size_t i = 0; i < func->vendor_count; i++) {
        if (passed_to(around, &func->vendor[i], start)) {
            return true;
        }
        for (size_t j = 0; j < around->handed.passed_count; j++) {
            if (text_equal(around->handed.passed[j].lib, func->vendor[i].lib)) {
                structure_bfs_visit(&around->bfs, around->handed.passed[j].node, node);
            }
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

static void add_library(struct structure_model *model, const struct structure_function *func, const struct structure_vendor *vendor, struct json_value *texts)
{
    struct buffer text;
    buffer_start(&text, model->arena);
    buffer_add_text(&text, structure_where(model->arena, func->file, vendor->line));
    buffer_add_string(&text, " library:");
    buffer_add_text(&text, vendor->lib);
    json_append(model->arena, texts, json_string(model->arena, buffer_text(&text)));
}

static void add_sites(const struct structure_around *around, size_t caller, size_t callee, struct json_value *texts)
{
    struct structure_model *model = around->model;
    const struct structure_function *func = model->nodes[caller].func;
    for (size_t i = 0; i < func->vendor_count; i++) {
        if (passed_to(around, &func->vendor[i], callee)) {
            add_library(model, func, &func->vendor[i], texts);
        }
    }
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

bool structure_around_finding(struct structure_around *around, const struct structure_bfs *direct, const struct structure_taken *taken)
{
    if (!reaches_thread(around->model, direct)) {
        return true;
    }
    struct structure_bfs *bfs = &around->bfs;
    structure_bfs_from(bfs, taken->node);
    for (size_t head = 0; head < bfs->count; head++) {
        size_t node = bfs->queue[head];
        bool reach = libraries_reach(around, node, taken->node);
        if (!reach && !pointers_reach(around, node, taken->node, &reach)) {
            return false;
        }
        if (reach) {
            around_finding(around, taken, node);
            return true;
        }
        structure_bfs_calls(around->model, bfs, node);
    }
    return true;
}
