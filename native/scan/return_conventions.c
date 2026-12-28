#include "return_conventions.h"

#include "expressions.h"
#include "fact_rows.h"
#include "node_stack.h"
#include "product_functions.h"
#include "pytext.h"
#include "sites.h"

struct return_scan {
    struct unit_scan *unit;
    const struct unit_file *source;
    struct text_set glue;
    struct id_map exported;
    struct fact_rows facts;
};

struct convention {
    const char *kind;
    struct text type;
};

static struct arena *arena_of(const struct return_scan *scan)
{
    return scan->facts.arena;
}

static void add_convention(struct return_scan *scan, const struct site *site, struct text name, const struct convention *convention)
{
    struct arena *arena = arena_of(scan);
    struct json_value *fact = site_json(arena, site);
    struct row_key key;
    json_put_literal(arena, fact, "name", json_string(arena, name));
    json_put_literal(arena, fact, "kind", json_string(arena, text_of(convention->kind)));
    json_put_literal(arena, fact, "type", json_string(arena, convention->type));
    site_key(&key, arena, site);
    row_key_text(&key, name);
    row_key_text(&key, text_of(convention->kind));
    row_key_text(&key, convention->type);
    row_key_order_ends(&key);
    fact_rows_add(&scan->facts, &key, fact);
}

static bool is_plain_signed(struct return_scan *scan, struct text type)
{
    const struct type_vocabulary *vocabulary = &scan->unit->types.vocabulary;
    struct type_tokens tokens = type_split(vocabulary, arena_of(scan), type);
    for (size_t i = 0; i < tokens.count; i++) {
        bool plain = false;
        for (int word = WORD_SIGNED; word < INTEGER_WORD_COUNT; word++) {
            plain = plain || tokens.items[i] == vocabulary->words[word];
        }
        if (!plain) {
            return false;
        }
    }
    return tokens.count > 0;
}

static bool resolves_to(struct return_scan *scan, struct text type, const char *const *spellings, size_t count)
{
    struct type_tokens tokens = c_type_tokens(&scan->unit->types, type);
    bool found = false;
    for (size_t i = 0; tokens.known && tokens.count == 1 && i < count; i++) {
        found = found || text_is(names_spelling(scan->unit->types.names, tokens.items[0]), spellings[i]);
    }
    return found;
}

static bool is_predicate(struct text name)
{
    static const char *const words[] = {"is_", "has_", "can_"};
    for (size_t start = 0; start < name.length; start++) {
        struct text rest = text_from(name, start);
        bool begins = start == 0 || name.bytes[start - 1] == '_';
        for (size_t i = 0; begins && i < sizeof words / sizeof words[0]; i++) {
            if (text_starts_with(rest, text_of(words[i])) && rest.length > text_of(words[i]).length) {
                return true;
            }
        }
    }
    return false;
}

static void note_later_members(struct return_scan *scan, const struct node *function, struct text result)
{
    static const char *const tag[] = {"enum"};
    struct c_types *types = &scan->unit->types;
    struct list members = c_type_record_types(types, result);
    const unsigned *items = members.items;
    for (size_t i = 1; i < members.count; i++) {
        struct text member = names_spelling(types->names, items[i]);
        if (items[i] != items[0] && resolves_to(scan, member, tag, 1)) {
            struct type_tokens tokens = type_split(&types->vocabulary, arena_of(scan), member);
            struct convention convention = {"member", tokens_joined(&types->vocabulary, arena_of(scan), &tokens)};
            struct site site = site_of_point(scan->unit->files, &function->location.expansion);
            add_convention(scan, &site, function->name, &convention);
        }
    }
}

static bool note_declaration(struct return_scan *scan, const struct node *function, struct text result)
{
    static const char *const boolean[] = {"_Bool"};
    struct convention convention = {NULL, result};
    if (is_plain_signed(scan, result)) {
        convention.kind = "integer";
    } else if (resolves_to(scan, result, boolean, 1) && !is_predicate(function->name)) {
        convention.kind = "bool";
    } else {
        note_later_members(scan, function, result);
        return false;
    }
    struct site site = site_of_point(scan->unit->files, &function->location.expansion);
    add_convention(scan, &site, function->name, &convention);
    return true;
}

static bool is_negative(struct node *value)
{
    struct literal literal = literal_of(peel_casts(value));
    return literal.known && literal.negative && literal.magnitude > 0;
}

static bool returns_signal(struct arena *arena, const struct node *statement, bool pointer)
{
    struct list stack = {NULL, 0, 0};
    node_push(arena, &stack, node_first_child(statement));
    while (stack.count > 0) {
        struct node *value = node_pop(&stack);
        struct node *inner = peel_casts(value);
        if (pointer ? is_null_constant(value) : is_negative(value)) {
            return true;
        }
        if (inner->kind == KIND_CONDITIONAL && inner->inner_count == 3) {
            node_push(arena, &stack, inner->inner[2]);
            node_push(arena, &stack, inner->inner[1]);
        }
    }
    return false;
}

static void note_returns(struct return_scan *scan, const struct node *function, const struct convention *convention)
{
    struct list stack = {NULL, 0, 0};
    node_push(arena_of(scan), &stack, node_body(function));
    while (stack.count > 0) {
        const struct node *node = node_pop(&stack);
        if (node->kind == KIND_RETURN && returns_signal(arena_of(scan), node, text_is(text_of(convention->kind), "null"))) {
            struct site site = site_of(scan->unit->files, node);
            add_convention(scan, &site, function->name, convention);
            return;
        }
        node_push_children(arena_of(scan), &stack, node);
    }
}

static void note_body(struct return_scan *scan, const struct node *function, struct text result, bool pointer)
{
    static const char *const integers[] = {"char", "signed_char", "short", "int", "long", "long_long"};
    struct convention convention = {"null", result};
    if (!pointer) {
        convention.kind = "negative";
    }
    if (pointer || resolves_to(scan, result, integers, sizeof integers / sizeof integers[0])) {
        note_returns(scan, function, &convention);
    }
}

static bool is_pointer(struct return_scan *scan, struct text type)
{
    struct type_tokens tokens = c_type_tokens(&scan->unit->types, type);
    return tokens.known && find_mark(&scan->unit->types.vocabulary, &tokens, MARK_STAR) < tokens.count;
}

static bool is_judged(struct return_scan *scan, const struct node *function)
{
    bool written = is_written_by_product(scan->unit->files, &scan->glue, function) && !is_written_by_gate(function);
    bool declared = function->location.expansion.file != scan->source || id_map_has(&scan->exported, function->previous);
    return written && declared && !node_is(function, NODE_STATIC);
}

static void note_function(struct return_scan *scan, const struct node *function)
{
    if (!is_judged(scan, function)) {
        return;
    }
    const unsigned *earlier = id_map_value(&scan->exported, function->previous);
    struct text result;
    bool whole = function_result(function->type, &result);
    result = whole ? result : function->type;
    bool refused = earlier != NULL ? *earlier != 0 : whole && note_declaration(scan, function, result);
    id_map_add(arena_of(scan), &scan->exported, function->identity, refused ? 1 : 0);
    if (!refused && node_body(function) != NULL) {
        note_body(scan, function, result, !whole || is_pointer(scan, result));
    }
}

struct json_value *return_convention_facts(struct unit_scan *unit, const struct unit_file *source, const struct list *glue)
{
    struct arena *arena = unit->work.arena;
    struct return_scan scan = {unit, source, {NULL, 0}, {{NULL, 0, 0}, NULL, 0}, {arena, {NULL, 0, 0}}};
    if (glue != NULL) {
        text_set_build(arena, glue->items, glue->count, &scan.glue);
    }
    for (size_t i = 0; i < unit->ast.root->inner_count; i++) {
        const struct node *node = unit->ast.root->inner[i];
        if (node != NULL && node->kind == KIND_FUNCTION) {
            note_function(&scan, node);
        }
    }
    return fact_rows_unique_json(&scan.facts);
}
