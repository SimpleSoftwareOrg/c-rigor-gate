#include "structure_handed.h"

#include <string.h>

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

static void add_taken(struct structure_model *model, struct structure_handed *handed, struct structure_taken entry)
{
    if (handed->taken_count == handed->taken_room) {
        handed->taken = grown(model->arena, handed->taken, sizeof *handed->taken, &handed->taken_room);
    }
    handed->taken[handed->taken_count++] = entry;
}

static void take_refs(struct structure_model *model, struct structure_handed *handed, const struct structure_sites *refs, size_t module)
{
    for (size_t i = 0; i < refs->count; i++) {
        struct structure_resolved resolved = structure_resolve(model, refs->items[i].target, module);
        for (size_t j = 0; j < resolved.count; j++) {
            size_t node = structure_resolved_at(&resolved, j);
            const struct text *own = model->nodes[node].func->type;
            const struct text **types = arena_allocate(model->arena, 2 * sizeof *types);
            types[0] = own == NULL ? NULL : refs->items[i].type;
            types[1] = own == NULL ? refs->items[i].type : own;
            struct structure_taken entry = {module, node, types, 2, false};
            add_taken(model, handed, entry);
        }
    }
}

static void add_passed(struct structure_model *model, struct structure_handed *handed, struct structure_passed entry)
{
    if (handed->passed_count == handed->passed_room) {
        handed->passed = grown(model->arena, handed->passed, sizeof *handed->passed, &handed->passed_room);
    }
    handed->passed[handed->passed_count++] = entry;
}

static void pass_to_library(struct structure_model *model, struct structure_handed *handed, const struct structure_vendor *vendor, size_t module)
{
    for (size_t i = 0; i < vendor->pass_count; i++) {
        struct structure_resolved resolved = structure_resolve(model, vendor->passes[i], module);
        for (size_t j = 0; j < resolved.count; j++) {
            struct structure_passed entry = {vendor->lib, structure_resolved_at(&resolved, j)};
            add_passed(model, handed, entry);
        }
    }
}

static void function_handed(struct structure_model *model, struct structure_handed *handed, const struct structure_function *func, size_t module)
{
    take_refs(model, handed, &func->refs, module);
    for (size_t i = 0; i < func->vendor_count; i++) {
        pass_to_library(model, handed, &func->vendor[i], module);
    }
}

void structure_handed_collect(struct structure_model *model, struct structure_handed *handed)
{
    memset(handed, 0, sizeof *handed);
    for (size_t module = 0; module < model->graded_count; module++) {
        const struct structure *structure = model->graded[module];
        for (size_t i = 0; i < structure->unit_count; i++) {
            take_refs(model, handed, &structure->units[i].refs, module);
            for (size_t j = 0; j < structure->units[i].function_count; j++) {
                function_handed(model, handed, &structure->units[i].functions[j], module);
            }
        }
    }
}
