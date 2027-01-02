#include "stored_values.h"

#include "code_text.h"
#include "hidden.h"
#include "latin1.h"
#include "node_kinds.h"
#include "placeholder.h"
#include "pytext.h"
#include "type_text.h"

enum value_class { VALUE_OTHER, VALUE_NUMBER, VALUE_POINTER, VALUE_RECORD };

struct stored_value {
    enum value_class class;
    struct text type;
    struct text original;
    bool null;
    bool fixed;
    bool chosen;
};

static struct span place_of(const struct ast_node *node)
{
    return node->span.known ? node->span : node->shown;
}

static bool has_sign(const struct ast_node *node)
{
    const struct json_value *opcode = ast_member(node->json, "opcode");
    bool sign = json_is_string(opcode, "-") || json_is_string(opcode, "+") || json_is_string(opcode, "~");
    return sign && ast_is(node, "UnaryOperator");
}

static bool wraps(const struct ast_node *node)
{
    bool casts = ast_is(node, "ImplicitCastExpr") || ast_is(node, "CStyleCastExpr") || ast_is(node, "ParenExpr") || ast_is(node, "ConstantExpr");
    return node->child_count == 1 && (casts || has_sign(node));
}

static struct ast_node *inside(struct ast_node *node)
{
    while (wraps(node)) {
        node = &node->children[0];
    }
    return node;
}

static struct span own_token(const struct ast_node *node)
{
    struct span whole = place_of(node);
    if (node->child_count == 0) {
        return whole;
    }
    struct span first = place_of(&node->children[0]);
    struct span last = place_of(&node->children[node->child_count - 1]);
    if (ast_is(node, "UnaryOperator")) {
        return (struct span){whole.known && first.known, whole.begin, first.begin};
    }
    return (struct span){ast_is(node, "BinaryOperator") && first.known && last.known, first.end, last.begin};
}

static bool has_own_mutant(const struct generator *generator, struct ast_node *node, size_t mark)
{
    struct span token = own_token(node);
    const struct mutant *mutants = generator->mutants.items;
    bool folded = node->child_count > 0 && ast_is_constant(generator->work, node);
    for (size_t i = mark; token.known && !folded && i < generator->mutants.count; i++) {
        const struct span *span = &mutants[i].span;
        if (span->begin >= token.begin && span->end <= token.end && span->end > span->begin) {
            return true;
        }
    }
    return false;
}

static struct span value_place(const struct generator *generator, struct ast_node *value)
{
    struct span place = hidden_value_span(generator, value);
    bool whole = ast_is(inside(value), "CompoundLiteralExpr") || ast_is_constant(generator->work, value);
    if (place.known || !whole) {
        return place;
    }
    place = value->shown;
    place.known = place.known && code_is_balanced(generator->work.arena, source_slice(&generator->source, place));
    return place;
}

static bool is_whole_only(struct text type)
{
    return text_contains(type, "[") || text_contains(type, "(") || type_names_complex(type);
}

static enum value_class class_of(struct generator *generator, const struct ast_node *value, struct text written)
{
    const struct json_value *type = ast_object(generator->work, value->json, "type");
    struct text deep = ast_member(type, "desugaredQualType") == NULL ? written : ast_text(generator->work, type, "desugaredQualType");
    if (text_contains(written, "*") || text_contains(deep, "*")) {
        return VALUE_POINTER;
    }
    if (written.length == 0 || is_whole_only(written) || is_whole_only(deep)) {
        return VALUE_OTHER;
    }
    return type_is_aggregate(written) || type_is_aggregate(deep) ? VALUE_RECORD : VALUE_NUMBER;
}

static bool is_null(const struct ast_node *node)
{
    return ast_is(node, "IntegerLiteral") && json_is_string(ast_member(node->json, "value"), "0");
}

static struct text joined(struct arena *arena, const struct text *parts, size_t count)
{
    struct buffer out;
    buffer_start(&out, arena);
    for (size_t i = 0; i < count; i++) {
        buffer_add_text(&out, parts[i]);
    }
    return buffer_text(&out);
}

static struct text other_value(struct arena *arena, const struct stored_value *stored)
{
    struct text rest = text_of(stored->class == VALUE_RECORD ? "){0}" : stored->null ? ")1" : ")0");
    if (stored->class == VALUE_NUMBER && stored->chosen) {
        const struct text parts[] = {text_of("("), stored->type, text_of(")(("), stored->original, text_of(") == 0)")};
        return joined(arena, parts, 5);
    }
    if (stored->class == VALUE_NUMBER) {
        const struct text parts[] = {text_of("("), stored->type, text_of(")!("), stored->original, text_of(")")};
        return joined(arena, parts, 5);
    }
    if (stored->fixed) {
        const struct text parts[] = {text_of("("), stored->type, rest};
        return joined(arena, parts, 3);
    }
    const struct text parts[] = {text_of("((void)("), stored->original, text_of("), ("), stored->type, rest, text_of(")")};
    return joined(arena, parts, 6);
}

static bool has_own_store(const struct ast_node *core)
{
    bool written = ast_is(core, "CompoundLiteralExpr") && core->span.known;
    return written || ast_is(core, "InitListExpr") || ast_is(core, "ImplicitValueInitExpr");
}

static void change_value(struct generator *generator, const struct scope *scope, struct ast_node *value, size_t mark)
{
    struct ast_node *core = inside(value);
    struct arena *arena = generator->work.arena;
    struct stored_value stored = {.fixed = scope->fixed, .null = is_null(core), .chosen = ast_is(core, "ConditionalOperator")};
    stored.type = ast_text(generator->work, ast_object(generator->work, value->json, "type"), "qualType");
    stored.class = class_of(generator, value, stored.type);
    bool null_pointer = stored.null && stored.class == VALUE_POINTER;
    if (has_own_store(core) || (!null_pointer && has_own_mutant(generator, core, mark))) {
        return;
    }
    struct span place = value_place(generator, value);
    if (stored.class != VALUE_OTHER && place.known) {
        stored.original = latin1_decode(arena, source_slice(&generator->source, place));
        generator_add(generator, scope->function, (struct change){MUTATION_STORED_VALUE, place, other_value(arena, &stored)});
    }
}

static bool is_value(const struct ast_node *node)
{
    return ast_member(node->json, "valueCategory") != NULL;
}

static bool in_one_macro(const struct ast_node *whole, const struct ast_node *part)
{
    struct span place = place_of(part);
    return !whole->span.known && whole->shown.known && place.begin == whole->shown.begin && place.end == whole->shown.end;
}

static void change_assigned(struct generator *generator, const struct scope *scope, struct ast_node *node, size_t mark)
{
    struct span target = place_of(&node->children[0]);
    struct span value = place_of(&node->children[1]);
    if (target.known && value.known && value.begin <= target.begin && target.end <= value.end) {
        struct sought_operator sought = {"=", target};
        hidden_note_operator(generator, scope->function->name, node, sought);
        return;
    }
    change_value(generator, scope, &node->children[1], mark);
}

static bool is_changed(const struct scope *scope, const struct ast_node *owner, struct ast_node *value)
{
    bool waits = !scope->fixed && is_placeholder(scope->function->body, owner, inside(value));
    return is_value(value) && !waits && !in_one_macro(owner, value);
}

void stored_values_of(struct generator *generator, const struct scope *scope, struct ast_node *node, size_t mark)
{
    bool assigns = ast_is(node, "BinaryOperator") && json_is_string(ast_member(node->json, "opcode"), "=");
    if (assigns && node->child_count == 2) {
        change_assigned(generator, scope, node, mark);
        return;
    }
    bool initialises = ast_is(node, "InitListExpr") || (ast_is(node, "VarDecl") && ast_member(node->json, "init") != NULL);
    for (size_t i = 0; initialises && i < node->child_count; i++) {
        if (is_changed(scope, node, &node->children[i])) {
            change_value(generator, scope, &node->children[i], mark);
        }
    }
}
