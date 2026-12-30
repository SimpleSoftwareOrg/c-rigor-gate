#include "premises.h"

#include "settled_value.h"

struct climb {
    struct c_types *types;
    struct list *premises;
    struct list passed;
    bool apart;
};

static void add_premise(struct arena *arena, struct list *premises, struct premise premise)
{
    struct premise *slot = list_add(arena, premises, sizeof *slot);
    *slot = premise;
}

static void differ(struct arena *arena, struct truth truth, struct list *premises)
{
    const struct node *node = truth.condition;
    if (text_is(node->operator, truth.holds ? "!=" : "==")) {
        struct premise premise = {node->inner[0], node->inner[1], false};
        add_premise(arena, premises, premise);
    }
}

static void compare(struct arena *arena, struct truth truth, struct list *premises)
{
    static const char *const less[] = {"<", "<="};
    static const char *const more[] = {">", ">="};
    const struct node *node = truth.condition;
    const struct node *left = node->inner[0];
    const struct node *right = node->inner[1];
    bool strict = (node->operator.length == 1) == truth.holds;
    if (node_operator_is(node, truth.holds ? less : more, 2)) {
        struct premise premise = {left, right, strict};
        add_premise(arena, premises, premise);
    } else if (node_operator_is(node, truth.holds ? more : less, 2)) {
        struct premise premise = {right, left, strict};
        add_premise(arena, premises, premise);
    } else if (text_is(node->operator, truth.holds ? "==" : "!=")) {
        struct premise first = {left, right, false};
        struct premise second = {right, left, false};
        add_premise(arena, premises, first);
        add_premise(arena, premises, second);
    }
}

static const struct node *plain_condition(const struct node *node)
{
    while (node != NULL && (node->kind == KIND_PARENTHESES || node->kind == KIND_IMPLICIT_CAST)) {
        node = node_only_child(node);
    }
    return node;
}

static void premises_of_pair(struct arena *arena, struct truth pair, struct list *premises)
{
    if (!text_is(pair.condition->operator, pair.holds ? "&&" : "||")) {
        if (pair.apart) {
            differ(arena, pair, premises);
        } else {
            compare(arena, pair, premises);
        }
        return;
    }
    for (size_t i = 0; i < 2; i++) {
        struct truth side = {pair.condition->inner[i], pair.holds, pair.apart};
        premises_of_condition(arena, side, premises);
    }
}

void premises_of_condition(struct arena *arena, struct truth truth, struct list *premises)
{
    static const char *const denial[] = {"!"};
    const struct node *node = plain_condition(truth.condition);
    if (node == NULL) {
        return;
    }
    if (node->kind == KIND_UNARY && node_operator_is(node, denial, 1)) {
        struct truth inner = {node_first_child(node), !truth.holds, truth.apart};
        premises_of_condition(arena, inner, premises);
    } else if (node->kind == KIND_BINARY && node->inner_count == 2) {
        struct truth pair = {node, truth.holds, truth.apart};
        premises_of_pair(arena, pair, premises);
    } else if (truth.apart && truth.holds) {
        struct premise apart_from_zero = {node, node, false};
        add_premise(arena, premises, apart_from_zero);
    }
}

static bool mentions(struct c_types *types, const struct node *node, const struct node *target)
{
    bool found = is_same_value(types, node, target);
    for (size_t i = 0; !found && i < node->inner_count; i++) {
        found = node->inner[i] != NULL && mentions(types, node->inner[i], target);
    }
    return found;
}

static bool changes(struct c_types *types, const struct node *node, const struct premise *premise)
{
    const struct node *target = written_value(node);
    bool found = target != NULL && (mentions(types, premise->small, target) || mentions(types, premise->large, target));
    for (size_t i = 0; !found && i < node->inner_count; i++) {
        found = node->inner[i] != NULL && changes(types, node->inner[i], premise);
    }
    return found;
}

static bool still_holds(const struct climb *climb, const struct premise *premise)
{
    const struct node *const *passed = climb->passed.items;
    for (size_t i = 0; i < climb->passed.count; i++) {
        if (changes(climb->types, passed[i], premise)) {
            return false;
        }
    }
    return true;
}

static void assume(struct climb *climb, struct truth truth)
{
    struct arena *arena = climb->types->work.arena;
    struct list found = {NULL, 0, 0};
    premises_of_condition(arena, truth, &found);
    const struct premise *premises = found.items;
    for (size_t i = 0; i < found.count; i++) {
        if (still_holds(climb, &premises[i])) {
            add_premise(arena, climb->premises, premises[i]);
        }
    }
}

static void pass(struct climb *climb, const struct node *node)
{
    const struct node **slot = list_add(climb->types->work.arena, &climb->passed, sizeof *slot);
    *slot = node;
}

static bool leaves(const struct node *node)
{
    while (node != NULL && node->kind == KIND_COMPOUND) {
        node = node->inner_count > 0 ? node->inner[node->inner_count - 1] : NULL;
    }
    return node != NULL && (node->kind == KIND_RETURN || node->kind == KIND_GOTO || node->kind == KIND_BREAK || node->kind == KIND_CONTINUE);
}

static bool is_label(const struct node *node)
{
    return node->kind == KIND_CASE || node->kind == KIND_DEFAULT || node->kind == KIND_LABEL;
}

static const struct node *labelled(const struct node *node)
{
    while (is_label(node) && node->inner_count > 0 && node->inner[node->inner_count - 1] != NULL) {
        node = node->inner[node->inner_count - 1];
    }
    return node;
}

static void climb_block(struct climb *climb, const struct trail *step)
{
    bool reached = !is_label(step->node);
    for (size_t i = step->index; i > 0; i--) {
        const struct node *before = step->upper->node->inner[i - 1];
        if (before == NULL) {
            continue;
        }
        const struct node *statement = labelled(before);
        if (reached && statement->kind == KIND_IF && statement->inner_count == 2 && leaves(statement->inner[1])) {
            struct truth truth = {statement->inner[0], false, climb->apart};
            assume(climb, truth);
        }
        reached = reached && !is_label(before);
        pass(climb, before);
    }
}

static void climb_loop(struct climb *climb, const struct trail *step)
{
    const struct node *loop = step->upper->node;
    size_t condition = loop->kind == KIND_FOR ? 2 : 0;
    if (loop->kind != KIND_DO && step->index > condition && node_has_content(loop->inner[condition])) {
        struct truth truth = {loop->inner[condition], true, climb->apart};
        assume(climb, truth);
    }
    pass(climb, loop);
}

static void climb_choice(struct climb *climb, const struct trail *step)
{
    const struct node *choice = step->upper->node;
    bool either = choice->kind == KIND_BINARY && text_is(choice->operator, "||");
    if (step->index > 0 && node_has_content(choice->inner[0])) {
        struct truth truth = {choice->inner[0], step->index == 1 && !either, climb->apart};
        assume(climb, truth);
    }
}

static bool is_choice(const struct node *node)
{
    static const char *const operators[] = {"&&", "||"};
    return node->kind == KIND_IF || node->kind == KIND_CONDITIONAL || (node->kind == KIND_BINARY && node_operator_is(node, operators, 2));
}

static void climb_place(struct climb *climb, const struct trail *place)
{
    for (const struct trail *step = place; step->upper != NULL; step = step->upper) {
        enum node_kind kind = step->upper->node->kind;
        if (kind == KIND_COMPOUND) {
            climb_block(climb, step);
        } else if (kind == KIND_FOR || kind == KIND_WHILE || kind == KIND_DO) {
            climb_loop(climb, step);
        } else if (is_choice(step->upper->node)) {
            climb_choice(climb, step);
        }
    }
}

void premises_of_place(struct c_types *types, const struct trail *place, struct list *premises)
{
    struct climb climb = {types, premises, {NULL, 0, 0}, false};
    climb_place(&climb, place);
}

void differences_of_place(struct c_types *types, const struct trail *place, struct list *premises)
{
    struct climb climb = {types, premises, {NULL, 0, 0}, true};
    climb_place(&climb, place);
}
