#include "structure_pointers.h"

#include "structure_types.h"
#include "symbols_kinds.h"

#include <string.h>

struct reached {
    struct text type;
    const size_t *nodes;
    size_t count;
    bool decided;
};

struct reached_types {
    struct reached *items;
    size_t count;
};

static bool take(struct text *word, const char *prefix)
{
    struct text start = text_of(prefix);
    if (!text_starts_with(*word, start)) {
        return false;
    }
    *word = (struct text){word->bytes + start.length, word->length - start.length};
    return true;
}

static size_t take_number(struct text *word)
{
    size_t number = 0;
    size_t used = 0;
    while (used < word->length && word->bytes[used] >= '0' && word->bytes[used] <= '9') {
        number = number * 10 + (size_t)(word->bytes[used++] - '0');
    }
    used += used < word->length ? 1 : 0;
    *word = (struct text){word->bytes + used, word->length - used};
    return number;
}

static struct pointer_place place_of(struct text word)
{
    static const char *const numbered[] = {
        [PLACE_PARAMETER] = "parameter ", [PLACE_LOCAL] = "local ", [PLACE_RESULT] = "result ", [PLACE_ARGUMENT] = "argument "};
    struct pointer_place place = {PLACE_UNKNOWN, 0, 0, take(&word, "through "), text_of("")};
    if (text_is(word, "static") || text_is(word, "return")) {
        place.kind = text_is(word, "static") ? PLACE_STATIC : PLACE_RETURN;
        return place;
    }
    for (size_t kind = PLACE_PARAMETER; kind <= PLACE_ARGUMENT; kind++) {
        if (take(&word, numbered[kind])) {
            place.kind = (enum place_kind)kind;
            place.number = take_number(&word);
            place.name = word;
            place.position = kind == PLACE_ARGUMENT ? take_number(&word) : 0;
            return place;
        }
    }
    return place;
}

bool pointer_same_place(const struct pointer_place *left, const struct pointer_place *right)
{
    bool same = left->kind == right->kind && left->number == right->number && left->position == right->position;
    return same && left->through == right->through && text_equal(left->name, right->name);
}

bool pointer_keeps_nothing(struct text name)
{
    return symbols_kinds_pure(name) || text_starts_with(name, text_of("__builtin_"));
}

bool pointer_returns_first(struct text name)
{
    static const char *const names[] = {"memcpy", "memmove", "memset", "memchr", "strchr", "strrchr", "strstr", "strpbrk"};
    take(&name, "__builtin_");
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) {
        if (text_is(name, names[i])) {
            return true;
        }
    }
    return false;
}

size_t pointer_parameter_count(const struct structure_model *model, size_t node)
{
    const struct structure_function *func = model->nodes[node].func;
    size_t count = (size_t)func->params->integer;
    bool variadic = func->type != NULL && func->type->length >= 5 && memcmp(func->type->bytes + func->type->length - 5, "... )", 5) == 0;
    return count - (variadic && count > 0 ? 1 : 0);
}

const struct pointer_call *pointer_call_of(const struct pointer_node *node, size_t number)
{
    for (size_t i = 0; i < node->call_count; i++) {
        if (node->calls[i].number == number) {
            return &node->calls[i];
        }
    }
    return NULL;
}

static const struct structure_site_entry *site_of_type(const struct structure_site_list *sites, struct text type)
{
    for (size_t i = 0; i < sites->count; i++) {
        const struct structure_site_entry *site = &sites->items[i];
        if (site->pointer && site->type != NULL && text_equal(*site->type, type)) {
            return site;
        }
    }
    return NULL;
}

static bool find_reached(struct structure_model *model, const struct structure_site_entry *site, struct reached *reached)
{
    size_t *nodes = arena_allocate(model->arena, (model->taken_count + 1) * sizeof *nodes);
    reached->nodes = nodes;
    reached->decided = site != NULL && model->typing.enabled && site->reason == NULL;
    for (size_t i = 0; reached->decided && i < model->taken_count; i++) {
        bool reach = false;
        if (!structure_may_reach(model, site, &model->taken[i], &reach)) {
            return false;
        }
        if (reach) {
            nodes[reached->count++] = model->taken[i].node;
        }
    }
    return true;
}

static const struct reached *reached_by(struct pointer_judge *judge, struct reached_types *types, size_t node, struct text type)
{
    for (size_t i = 0; i < types->count; i++) {
        if (text_equal(types->items[i].type, type)) {
            return &types->items[i];
        }
    }
    struct reached *fresh = &types->items[types->count++];
    *fresh = (struct reached){type, NULL, 0, false};
    const struct structure_site_entry *site = site_of_type(&judge->model->sites[node], type);
    return find_reached(judge->model, site, fresh) ? fresh : NULL;
}

static void read_named(struct structure_model *model, size_t node, struct text target, struct pointer_call *call)
{
    const struct structure_node *entry = &model->nodes[node];
    size_t total = 0;
    for (size_t i = 0; i < entry->module_count; i++) {
        total += structure_resolve(model, target, entry->modules[i]).count;
    }
    size_t *callees = arena_allocate(model->arena, (total + 1) * sizeof *callees);
    for (size_t i = 0; i < entry->module_count; i++) {
        struct structure_resolved resolved = structure_resolve(model, target, entry->modules[i]);
        for (size_t j = 0; j < resolved.count; j++) {
            callees[call->callee_count++] = structure_resolved_at(&resolved, j);
        }
    }
    call->callees = callees;
    call->name = target;
}

static bool read_calls(struct pointer_judge *judge, struct reached_types *types, size_t index)
{
    const struct structure_facts *facts = &judge->model->nodes[index].func->pointer_calls;
    struct pointer_node *node = &judge->nodes[index];
    node->calls = arena_allocate(judge->model->arena, (facts->count + 1) * sizeof *node->calls);
    for (size_t i = 0; i < facts->count; i++) {
        const struct structure_fact *fact = &facts->items[i];
        struct text number = fact->name;
        struct pointer_call *call = &node->calls[node->call_count++];
        *call = (struct pointer_call){take_number(&number), NULL, 0, text_of(""), fact->target.length == 0};
        if (!call->is_pointer) {
            read_named(judge->model, index, fact->target, call);
            continue;
        }
        const struct reached *reached = reached_by(judge, types, index, fact->kind);
        if (reached == NULL) {
            return false;
        }
        call->callees = reached->nodes;
        call->callee_count = reached->count;
    }
    return true;
}

static void read_moves(struct pointer_judge *judge, size_t index)
{
    const struct structure_facts *facts = &judge->model->nodes[index].func->pointer_moves;
    struct pointer_node *node = &judge->nodes[index];
    node->moves = arena_allocate(judge->model->arena, (facts->count + 1) * sizeof *node->moves);
    for (size_t i = 0; i < facts->count; i++) {
        const struct structure_fact *fact = &facts->items[i];
        node->moves[node->move_count++] = (struct pointer_move){fact, place_of(fact->from), place_of(fact->target)};
    }
}

bool pointer_nodes_read(struct pointer_judge *judge)
{
    struct structure_model *model = judge->model;
    size_t calls = 0;
    judge->nodes = arena_allocate(model->arena, (model->node_count + 1) * sizeof *judge->nodes);
    memset(judge->nodes, 0, (model->node_count + 1) * sizeof *judge->nodes);
    for (size_t i = 0; i < model->node_count; i++) {
        calls += model->nodes[i].func->pointer_calls.count;
    }
    struct reached_types types = {arena_allocate(model->arena, (calls + 1) * sizeof *types.items), 0};
    for (size_t i = 0; i < model->node_count; i++) {
        read_moves(judge, i);
        if (!read_calls(judge, &types, i)) {
            return false;
        }
    }
    return true;
}
