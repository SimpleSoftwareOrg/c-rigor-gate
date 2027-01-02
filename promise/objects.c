#include "objects.h"

#include <string.h>

enum { VARIABLES_MAX = 1U << 16, ROUNDS_MAX = 200 };

typedef struct {
    uint32_t parameter;
    bool file_scope;
    bool lasting;
    bool shared;
    bool constant;
    bool changed;
    effect_set_t points;
} variable_t;

static variable_t g_variables[VARIABLES_MAX];
static uint32_t g_variable_count;

static bool is_variable(uint32_t object)
{
    return object >= (uint32_t)OBJECT_VARIABLE;
}

static variable_t *variable_of(uint32_t object)
{
    return &g_variables[object - (uint32_t)OBJECT_VARIABLE];
}

uint32_t tree_end(uint32_t node)
{
    uint32_t place = node;
    while (tree_node(place)->next == TREE_NONE) {
        if (tree_node(place)->parent == TREE_NONE) {
            return tree_unit_end(tree_unit_of(node));
        }
        place = tree_node(place)->parent;
    }
    return tree_node(place)->next;
}

static bool is_value(uint32_t node)
{
    uint8_t kind = tree_node(node)->kind;
    return kind != TREE_IGNORED && kind != TREE_RECORD && kind != TREE_TYPE_NAME;
}

uint32_t tree_part(uint32_t node, uint32_t number)
{
    for (uint32_t child = tree_node(node)->first; child != TREE_NONE; child = tree_node(child)->next) {
        if (is_value(child) && number-- == 0U) {
            return child;
        }
    }
    return TREE_NONE;
}

uint32_t tree_skip_parens(uint32_t node)
{
    while (node != TREE_NONE && tree_node(node)->kind == TREE_PAREN) {
        node = tree_part(node, 0U);
    }
    return node;
}

bool tree_null_constant(uint32_t node)
{
    node = tree_skip_parens(node);
    while (node != TREE_NONE && tree_node(node)->kind == TREE_CAST && tree_node(node)->cast != CAST_NULL) {
        node = tree_skip_parens(tree_part(node, 0U));
    }
    return node != TREE_NONE && tree_node(node)->kind == TREE_CAST;
}

bool object_constant(uint32_t object)
{
    return is_variable(object) && variable_of(object)->constant;
}

bool object_automatic(uint32_t object)
{
    return is_variable(object) && !variable_of(object)->file_scope && !variable_of(object)->lasting;
}

uint32_t object_steady_parameter(uint32_t object)
{
    if (!is_variable(object) || variable_of(object)->shared || variable_of(object)->changed) {
        return PARAMETERS_MAX;
    }
    return variable_of(object)->parameter;
}

static bool meets_variable(uint32_t object, const variable_t *variable)
{
    if (object == OBJECT_WORLD) {
        return variable->shared || variable->file_scope || variable->lasting;
    }
    if (object == OBJECT_ANY) {
        return variable->shared;
    }
    return object != OBJECT_LIBRARY && variable->shared && (variable->file_scope || variable->lasting);
}

bool objects_may_meet(uint32_t left, uint32_t right)
{
    if (left == OBJECT_EVERY || right == OBJECT_EVERY) {
        return true;
    }
    if (is_variable(left) && is_variable(right)) {
        return left == right;
    }
    if (is_variable(left)) {
        return meets_variable(right, variable_of(left));
    }
    if (is_variable(right)) {
        return meets_variable(left, variable_of(right));
    }
    if (left == OBJECT_LIBRARY || right == OBJECT_LIBRARY) {
        return left == right || left == OBJECT_WORLD || right == OBJECT_WORLD;
    }
    return true;
}

/* The object of a name, or OBJECT_EVERY when it is no variable. */
static uint32_t named_object(uint32_t node)
{
    const tree_node_t *name = tree_node(node);
    if (name->kind != TREE_NAME || name->ref == TREE_NONE) {
        return OBJECT_EVERY;
    }
    const tree_node_t *declaration = tree_node(name->ref);
    bool variable = declaration->kind == TREE_VARIABLE || declaration->kind == TREE_PARAMETER;
    return variable && declaration->ref != TREE_NONE ? declaration->ref : OBJECT_EVERY;
}

static bool names_function(uint32_t node)
{
    const tree_node_t *name = tree_node(node);
    return name->kind == TREE_NAME && name->ref != TREE_NONE && tree_node(name->ref)->kind == TREE_FUNCTION;
}

static uint32_t member_name(const tree_node_t *member)
{
    if (member->ref == TREE_NONE || tree_node(member->ref)->name == TREE_NONE) {
        return TREE_NONE;
    }
    uint32_t record = tree_node(member->ref)->parent;
    bool exact = record != TREE_NONE && tree_node(record)->kind == TREE_RECORD && (tree_node(record)->flags & TREE_UNION) == 0U;
    return exact ? tree_node(member->ref)->name : TREE_NONE;
}

static void add_member(effect_set_t *out, const effect_set_t *base, uint32_t member)
{
    for (uint32_t idx = 0U; idx < base->count; idx++) {
        effect_item_t item = base->items[idx];
        if (item.member == TREE_NONE && item.via != TREE_NONE) {
            item.member = member;
            item.via = member == TREE_NONE ? TREE_NONE : item.via;
        }
        effect_add(out, item);
    }
}

/* After arithmetic, a cast or an index the pointer may stand in another member. */
static void add_loose(effect_set_t *out, const effect_set_t *base)
{
    for (uint32_t idx = 0U; idx < base->count; idx++) {
        effect_add(out, effect_plain(base->items[idx].object));
    }
}

static uint32_t pointer_part(uint32_t node)
{
    uint32_t first = tree_part(node, 0U);
    return first != TREE_NONE && tree_node(first)->type == TYPE_POINTER ? first : tree_part(node, 1U);
}

static bool is_decay(uint32_t node)
{
    node = tree_skip_parens(node);
    return node != TREE_NONE && tree_node(node)->kind == TREE_CAST && tree_node(node)->cast == CAST_DECAY;
}

static void place_of_index(uint32_t node, effect_set_t *out)
{
    uint32_t base = pointer_part(node);
    effect_set_t inner = {0};
    objects_of_pointer(base, &inner);
    if (is_decay(base)) {
        effect_join(out, &inner);
    } else {
        add_loose(out, &inner);
    }
}

static void place_of_member(uint32_t node, effect_set_t *out)
{
    uint32_t base = tree_part(node, 0U);
    effect_set_t inner = {0};
    if ((tree_node(node)->flags & TREE_ARROW) != 0U) {
        objects_of_pointer(base, &inner);
    } else {
        objects_of_place(base, &inner);
    }
    add_member(out, &inner, member_name(tree_node(node)));
}

static void place_of_name(uint32_t node, effect_set_t *out)
{
    if (names_function(node)) {
        return;
    }
    uint32_t object = named_object(node);
    effect_item_t item = effect_plain(object);
    item.via = object == OBJECT_EVERY ? TREE_NONE : object;
    effect_add(out, item);
}

bool objects_fresh(uint32_t node)
{
    for (;;) {
        node = tree_skip_parens(node);
        if (node == TREE_NONE) {
            return false;
        }
        const tree_node_t *place = tree_node(node);
        if (place->kind == TREE_COMPOUND_LITERAL || place->kind == TREE_LITERAL) {
            return true;
        }
        if (place->kind != TREE_MEMBER || (place->flags & TREE_ARROW) != 0U) {
            return false;
        }
        node = tree_part(node, 0U);
    }
}

static void place_of_choice(uint32_t node, effect_set_t *out)
{
    const tree_node_t *place = tree_node(node);
    if (place->kind == TREE_CONDITIONAL) {
        objects_of_place(tree_part(node, 1U), out);
        objects_of_place(tree_part(node, 2U), out);
    } else if (place->kind == TREE_BINARY && place->op == OP_COMMA) {
        objects_of_place(tree_part(node, 1U), out);
    } else if (place->kind == TREE_BINARY && place->op == OP_ASSIGN) {
        objects_of_place(tree_part(node, 0U), out);
    } else if (place->kind == TREE_CAST) {
        objects_of_place(tree_part(node, 0U), out);
    } else {
        effect_add(out, effect_plain(place->kind == TREE_CALL || place->kind == TREE_COMPOUND_LITERAL ? OBJECT_ANY : OBJECT_EVERY));
    }
}

void objects_of_place(uint32_t node, effect_set_t *out)
{
    node = tree_skip_parens(node);
    if (node == TREE_NONE) {
        effect_add(out, effect_plain(OBJECT_EVERY));
        return;
    }
    const tree_node_t *place = tree_node(node);
    if (place->kind == TREE_NAME) {
        place_of_name(node, out);
    } else if (place->kind == TREE_MEMBER) {
        place_of_member(node, out);
    } else if (place->kind == TREE_SUBSCRIPT) {
        place_of_index(node, out);
    } else if (place->kind == TREE_UNARY && place->op == OP_DEREFERENCE) {
        objects_of_pointer(tree_part(node, 0U), out);
    } else if (place->kind != TREE_LITERAL) {
        place_of_choice(node, out);
    }
}

static void pointer_from_place(uint32_t node, effect_set_t *out)
{
    node = tree_skip_parens(node);
    uint32_t object = node == TREE_NONE ? (uint32_t)OBJECT_EVERY : named_object(node);
    if (object == OBJECT_EVERY) {
        effect_add(out, effect_plain(OBJECT_ANY));
        return;
    }
    const variable_t *variable = variable_of(object);
    if (variable->shared || !object_automatic(object)) {
        effect_item_t item = {OBJECT_ANY, object, TREE_NONE, false};
        effect_add(out, item);
        return;
    }
    for (uint32_t idx = 0U; idx < variable->points.count; idx++) {
        effect_item_t item = {variable->points.items[idx].object, object, TREE_NONE, false};
        effect_add(out, item);
    }
}

static void pointer_from_cast(uint32_t node, effect_set_t *out)
{
    const tree_node_t *cast = tree_node(node);
    uint32_t inner = tree_part(node, 0U);
    if (cast->cast == CAST_READ) {
        pointer_from_place(inner, out);
    } else if (cast->cast == CAST_DECAY) {
        objects_of_place(inner, out);
    } else if (cast->cast == CAST_FROM_INTEGER) {
        effect_add(out, effect_plain(OBJECT_ANY));
    } else if (cast->cast != CAST_NULL) {
        effect_set_t base = {0};
        objects_of_pointer(inner, &base);
        add_loose(out, &base);
    }
}

static void pointer_from_operator(uint32_t node, effect_set_t *out)
{
    const tree_node_t *value = tree_node(node);
    effect_set_t base = {0};
    if (value->kind == TREE_BINARY && (value->op == OP_COMMA || value->op == OP_ASSIGN)) {
        objects_of_pointer(tree_part(node, 1U), out);
        return;
    }
    if (value->kind == TREE_BINARY) {
        objects_of_pointer(pointer_part(node), &base);
    } else {
        pointer_from_place(tree_part(node, 0U), &base);
    }
    add_loose(out, &base);
}

static void pointer_from_other(uint32_t node, effect_set_t *out)
{
    const tree_node_t *value = tree_node(node);
    if (value->kind == TREE_CONDITIONAL) {
        objects_of_pointer(tree_part(node, 1U), out);
        objects_of_pointer(tree_part(node, 2U), out);
    } else if (value->kind == TREE_INIT_LIST) {
        objects_of_pointer(tree_part(node, 0U), out);
    } else if (value->kind == TREE_CALL) {
        effect_add(out, effect_plain(OBJECT_ANY));
        effect_add(out, effect_plain(OBJECT_LIBRARY));
    } else if (value->kind == TREE_MEMBER) {
        effect_add(out, effect_plain(OBJECT_ANY));
    } else if (value->kind != TREE_LITERAL && value->kind != TREE_NAME) {
        effect_add(out, effect_plain(OBJECT_EVERY));
    }
}

void objects_of_pointer(uint32_t node, effect_set_t *out)
{
    node = tree_skip_parens(node);
    if (node == TREE_NONE) {
        return;
    }
    const tree_node_t *value = tree_node(node);
    bool step = value->kind == TREE_UNARY && value->op == OP_STEP;
    if (value->kind == TREE_CAST) {
        pointer_from_cast(node, out);
    } else if (value->kind == TREE_UNARY && value->op == OP_ADDRESS) {
        objects_of_place(tree_part(node, 0U), out);
    } else if (value->kind == TREE_BINARY || value->kind == TREE_COMPOUND_ASSIGN || step) {
        pointer_from_operator(node, out);
    } else {
        pointer_from_other(node, out);
    }
}

static bool new_variable(uint32_t *slot, const char **error)
{
    if (g_variable_count >= (uint32_t)VARIABLES_MAX) {
        *error = "too many variables for the order check";
        return false;
    }
    memset(&g_variables[g_variable_count], 0, sizeof g_variables[0]);
    g_variables[g_variable_count].parameter = PARAMETERS_MAX;
    *slot = (uint32_t)OBJECT_VARIABLE + g_variable_count++;
    return true;
}

static bool collect_linked(uint32_t node, uint32_t unit, const char **error)
{
    tree_node_t *declaration = tree_node(node);
    uint32_t *own = linkage_slot(declaration->name, unit, false);
    bool internal = (declaration->flags & TREE_STATIC) != 0U || (own != NULL && *own != TREE_NONE);
    uint32_t *slot = internal ? own : linkage_slot(declaration->name, TREE_NONE, false);
    if (slot == NULL) {
        *error = "too many names for the order check";
        return false;
    }
    bool known = *slot != TREE_NONE;
    if (!known && !new_variable(slot, error)) {
        return false;
    }
    declaration->ref = *slot;
    variable_t *variable = variable_of(*slot);
    variable->file_scope = true;
    variable->shared = variable->shared || !internal;
    variable->constant = (declaration->flags & TREE_CONST) != 0U && (!known || variable->constant);
    return true;
}

static bool collect_local(uint32_t node, const char **error)
{
    tree_node_t *declaration = tree_node(node);
    uint32_t object = 0U;
    if (!new_variable(&object, error)) {
        return false;
    }
    declaration->ref = object;
    variable_of(object)->lasting = (declaration->flags & TREE_STATIC) != 0U;
    variable_of(object)->constant = (declaration->flags & TREE_CONST) != 0U && declaration->type != TYPE_POINTER;
    return true;
}

static bool collect_parameters(uint32_t function, const char **error)
{
    uint32_t number = 0U;
    for (uint32_t child = tree_node(function)->first; child != TREE_NONE; child = tree_node(child)->next) {
        if (tree_node(child)->kind != TREE_PARAMETER) {
            continue;
        }
        if (!collect_local(child, error)) {
            return false;
        }
        variable_t *variable = variable_of(tree_node(child)->ref);
        variable->parameter = number < PARAMETERS_MAX ? number : PARAMETERS_MAX;
        bool known = number < PARAMETERS_MAX;
        effect_add(&variable->points, effect_plain(known ? OBJECT_PARAMETER + number : (uint32_t)OBJECT_EVERY));
        number++;
    }
    return true;
}

static bool collect_unit(uint32_t unit, const char **error)
{
    uint32_t end = tree_unit_end(unit);
    for (uint32_t node = tree_unit(unit)->first; node < end; node++) {
        const tree_node_t *item = tree_node(node);
        bool valid = true;
        if (item->kind == TREE_VARIABLE) {
            bool linked = (item->flags & (TREE_FILE_SCOPE | TREE_EXTERN)) != 0U;
            valid = linked ? collect_linked(node, unit, error) : collect_local(node, error);
        } else if (item->kind == TREE_FUNCTION && (item->flags & TREE_BODY) != 0U) {
            valid = collect_parameters(node, error);
        }
        if (!valid) {
            return false;
        }
    }
    return true;
}

/* The variable that holds the bytes of a place, or OBJECT_EVERY when a pointer leads to it. */
static uint32_t root_object(uint32_t node)
{
    for (;;) {
        node = tree_skip_parens(node);
        if (node == TREE_NONE) {
            return OBJECT_EVERY;
        }
        const tree_node_t *place = tree_node(node);
        if (place->kind == TREE_SUBSCRIPT && is_decay(pointer_part(node))) {
            node = tree_part(tree_skip_parens(pointer_part(node)), 0U);
        } else if (place->kind == TREE_MEMBER && (place->flags & TREE_ARROW) == 0U) {
            node = tree_part(node, 0U);
        } else {
            return named_object(node);
        }
    }
}

static bool indexed_at_once(uint32_t node)
{
    uint32_t parent = tree_node(node)->parent;
    while (parent != TREE_NONE && tree_node(parent)->kind == TREE_PAREN) {
        parent = tree_node(parent)->parent;
    }
    return parent != TREE_NONE && tree_node(parent)->kind == TREE_SUBSCRIPT;
}

static void mark_shared(uint32_t node)
{
    const tree_node_t *item = tree_node(node);
    bool address = item->kind == TREE_UNARY && item->op == OP_ADDRESS;
    bool decay = item->kind == TREE_CAST && item->cast == CAST_DECAY && !indexed_at_once(node);
    if (!address && !decay) {
        return;
    }
    uint32_t object = root_object(tree_part(node, 0U));
    if (is_variable(object)) {
        variable_of(object)->shared = true;
    }
}

static void mark_changed(uint32_t node)
{
    const tree_node_t *item = tree_node(node);
    bool assigned = item->kind == TREE_COMPOUND_ASSIGN || (item->kind == TREE_BINARY && item->op == OP_ASSIGN) ||
                    (item->kind == TREE_UNARY && item->op == OP_STEP);
    if (!assigned) {
        return;
    }
    uint32_t object = root_object(tree_part(node, 0U));
    if (is_variable(object)) {
        variable_of(object)->changed = true;
    }
}

static bool points_more(uint32_t object, uint32_t value)
{
    if (!is_variable(object) || value == TREE_NONE) {
        return false;
    }
    effect_set_t found = {0};
    objects_of_pointer(value, &found);
    effect_set_t *points = &variable_of(object)->points;
    effect_set_t before = *points;
    add_loose(points, &found);
    return points->count != before.count || points->items[0].object != before.items[0].object;
}

static bool follow_pointer(uint32_t node)
{
    const tree_node_t *item = tree_node(node);
    if (item->type != TYPE_POINTER) {
        return false;
    }
    if (item->kind == TREE_VARIABLE && item->ref != TREE_NONE) {
        return points_more(item->ref, tree_part(node, 0U));
    }
    if (item->kind == TREE_BINARY && item->op == OP_ASSIGN) {
        return points_more(root_object(tree_part(node, 0U)), tree_part(node, 1U));
    }
    return false;
}

static bool follow_pointers(const char **error)
{
    for (uint32_t round = 0U; round < (uint32_t)ROUNDS_MAX; round++) {
        bool more = false;
        for (uint32_t node = 0U; node < tree_node_count(); node++) {
            more = follow_pointer(node) || more;
        }
        if (!more) {
            return true;
        }
    }
    *error = "the pointers of the program are too entangled for the order check";
    return false;
}

bool objects_collect(const char **error)
{
    g_variable_count = 0U;
    linkage_reset();
    for (uint32_t unit = 0U; unit < tree_unit_count(); unit++) {
        if (!collect_unit(unit, error)) {
            return false;
        }
    }
    for (uint32_t node = 0U; node < tree_node_count(); node++) {
        mark_shared(node);
        mark_changed(node);
    }
    return follow_pointers(error);
}
