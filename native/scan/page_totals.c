#include "page_totals.h"

#include "integer_shapes.h"
#include "macro_numbers.h"
#include "page_records.h"
#include "premises.h"
#include "product_functions.h"
#include "sites.h"

#include <string.h>

struct page_use {
    const struct page_record *record;
    unsigned variable;
    struct text name;
    const struct node *asked;
    bool fixed;
    bool read;
    bool moved;
    bool looped;
};

struct page_scan {
    struct unit_scan *unit;
    struct page_records records;
    unsigned statement;
    struct list uses;
    struct fact_rows rows;
};

struct page_row {
    const struct node *place;
    const char *kind;
    struct text name;
};

static void add_row(struct page_scan *scan, const struct page_row *row)
{
    struct arena *arena = scan->rows.arena;
    struct site site = site_of(scan->unit->files, row->place);
    struct json_value *fact = site_json(arena, &site);
    struct row_key key;
    json_put_literal(arena, fact, "name", json_string(arena, row->name));
    json_put_literal(arena, fact, "kind", json_literal(arena, row->kind));
    site_key(&key, arena, &site);
    row_key_text(&key, row->name);
    row_key_text(&key, text_of(row->kind));
    row_key_order_ends(&key);
    fact_rows_add(&scan->rows, &key, fact);
}

static struct text dotted(struct arena *arena, struct text page, struct text total)
{
    struct buffer name;
    buffer_start(&name, arena);
    buffer_add_text(&name, page);
    buffer_add_byte(&name, '.');
    buffer_add_text(&name, total);
    return buffer_text(&name);
}

static bool is_wrapper(const struct node *node)
{
    return node->kind == KIND_PARENTHESES || node->kind == KIND_IMPLICIT_CAST || node->kind == KIND_EXPLICIT_CAST;
}

static struct trail user_of(const struct trail *place)
{
    while (place->upper != NULL && place->upper->node->kind == KIND_PARENTHESES) {
        place = place->upper;
    }
    return *place;
}

static bool is_written(const struct trail *place)
{
    const struct trail *upper = place->upper;
    bool assigns = upper != NULL && ((upper->node->kind == KIND_BINARY && text_is(upper->node->operator, "=")) ||
                                     upper->node->kind == KIND_COMPOUND_ASSIGN);
    return assigns && place->index == 0;
}

static bool is_dropped(const struct trail *place)
{
    static const char *const keeping[] = {"=", "&&", "||"};
    const struct trail *upper = place->upper;
    while (upper != NULL && upper->node->cast != CAST_TO_VOID) {
        const struct node *node = upper->node;
        bool joins = node->kind == KIND_UNARY || (node->kind == KIND_BINARY && !node_operator_is(node, keeping, 3));
        if (!joins && !is_wrapper(node)) {
            return false;
        }
        upper = upper->upper;
    }
    return upper != NULL;
}

static bool is_room(const struct named_numbers *numbers, const struct node *value)
{
    unsigned long long number = 0;
    while (value != NULL && is_wrapper(value)) {
        value = node_first_child(value);
    }
    if (value == NULL || value->kind == KIND_TYPE_TRAIT) {
        return value != NULL;
    }
    if (number_of(numbers, value, &number)) {
        return number > 1;
    }
    return value->kind == KIND_BINARY && value->inner_count == 2 && is_room(numbers, value->inner[0]) && is_room(numbers, value->inner[1]);
}

static const struct node *written_list(const struct node *holder)
{
    for (size_t i = 0; holder != NULL && i < holder->inner_count; i++) {
        if (holder->inner[i] != NULL && holder->inner[i]->kind == KIND_INIT_LIST) {
            return holder->inner[i];
        }
    }
    return NULL;
}

static bool is_moving(struct unit_scan *unit, const struct node *value)
{
    unsigned long long number = 0;
    return value != NULL && value->kind != KIND_IMPLICIT_VALUE && integer_shape_of(&unit->types, node_type(value)) != NULL &&
           !number_of(&unit->numbers, value, &number);
}

static bool is_moved_by(struct unit_scan *unit, const struct page_record *record, const struct node *list)
{
    for (size_t i = 0; list != NULL && i < list->inner_count; i++) {
        if (i != record->room_place && i != record->total_place && is_moving(unit, list->inner[i])) {
            return true;
        }
    }
    return false;
}

static void note_values(struct page_scan *scan, struct page_use *use, const struct node *holder)
{
    const struct node *list = written_list(holder);
    size_t room = use->record->room_place;
    use->fixed = list != NULL && room < list->inner_count && is_room(&scan->unit->numbers, list->inner[room]);
    use->moved = use->moved || is_moved_by(scan->unit, use->record, list);
}

static void note_variable(struct page_scan *scan, const struct node *variable)
{
    const struct page_record *record = page_record_of(&scan->records, variable->type);
    if (record != NULL) {
        struct page_use *use = list_add(scan->rows.arena, &scan->uses, sizeof *use);
        memset(use, 0, sizeof *use);
        use->record = record;
        use->variable = variable->identity;
        use->name = variable->name;
        note_values(scan, use, variable);
    }
}

static struct page_use *use_of(const struct page_scan *scan, const struct node *reference)
{
    struct page_use *uses = scan->uses.items;
    for (size_t i = 0; reference->referenced != NULL && i < scan->uses.count; i++) {
        if (uses[i].variable == reference->referenced->identity) {
            return &uses[i];
        }
    }
    return NULL;
}

static bool is_statement(const struct page_scan *scan, const struct node *node)
{
    struct node *callee = node->kind == KIND_CALL ? node_first_child(node) : NULL;
    const struct node *function = callee == NULL ? NULL : function_reference(peel(callee));
    return function != NULL && scan->statement != NAME_NONE && function->identity == scan->statement;
}

static void judge_member(struct page_scan *scan, struct page_use *use, const struct trail *member)
{
    struct trail place = user_of(member);
    if (member->node->member == use->record->total) {
        use->read = use->read || !(is_written(&place) || is_dropped(&place));
    } else if (member->node->member == use->record->room && is_written(&place)) {
        use->fixed = is_room(&scan->unit->numbers, place.upper->node->inner[1]);
    } else if (is_written(&place)) {
        const struct node *change = place.upper->node;
        use->moved = use->moved || change->kind == KIND_COMPOUND_ASSIGN || is_moving(scan->unit, change->inner[1]);
    }
}

struct handing {
    const struct node *call;
    bool only_read;
    bool looped;
};

static bool is_looped(const struct trail *place)
{
    while (place != NULL && place->node->kind != KIND_FOR && place->node->kind != KIND_WHILE && place->node->kind != KIND_DO) {
        place = place->upper;
    }
    return place != NULL;
}

static struct handing handing_of(const struct trail *address)
{
    const struct trail *place = address;
    bool only_read = false;
    while (place->upper != NULL && is_wrapper(place->upper->node)) {
        place = place->upper;
        only_read = only_read || text_starts_with(node_type(place->node), text_of("const "));
    }
    bool handed = place->upper != NULL && place->upper->node->kind == KIND_CALL && place->index > 0;
    return (struct handing){handed ? place->upper->node : NULL, only_read, handed && is_looped(place)};
}

static void judge_address(struct page_use *use, const struct trail *address)
{
    struct handing handing = handing_of(address);
    if (handing.call != NULL && !handing.only_read) {
        use->asked = use->asked == NULL ? handing.call : use->asked;
        use->looped = use->looped || handing.looped;
    } else {
        use->read = use->read || !is_dropped(address);
    }
}

static void judge_reference(struct page_scan *scan, const struct trail *place)
{
    struct page_use *use = use_of(scan, place->node);
    if (use == NULL) {
        return;
    }
    struct trail whole = user_of(place);
    const struct trail *upper = whole.upper;
    if (upper != NULL && upper->node->kind == KIND_MEMBER) {
        judge_member(scan, use, upper);
    } else if (upper != NULL && upper->node->kind == KIND_UNARY && text_is(upper->node->operator, "&")) {
        judge_address(use, upper);
    } else if (is_written(&whole)) {
        note_values(scan, use, peel_casts(whole.upper->node->inner[1]));
    } else {
        use->read = use->read || !is_dropped(&whole);
    }
}

static void report(struct page_scan *scan, const struct page_use *use)
{
    bool walks = use->moved && use->looped;
    if (use->asked != NULL && use->fixed && !use->read && !walks) {
        struct page_row row = {use->asked, "unread", dotted(scan->rows.arena, use->name, use->record->total_name)};
        add_row(scan, &row);
    }
}

static void judge_literal(struct page_scan *scan, const struct trail *place)
{
    const struct node *literal = place->node;
    struct trail whole = user_of(place);
    bool lent = whole.upper != NULL && whole.upper->node->kind == KIND_UNARY && text_is(whole.upper->node->operator, "&");
    struct page_use use = {page_record_of(&scan->records, literal->type), NAME_NONE, literal->type, NULL, false, false, false, false};
    if (use.record != NULL && lent) {
        note_values(scan, &use, literal);
        judge_address(&use, whole.upper);
        report(scan, &use);
    }
}

static void note_statement(struct page_scan *scan, const struct node *call)
{
    struct node *given = call->inner_count > 1 && call->inner[1] != NULL ? peel_casts(call->inner[1]) : NULL;
    const struct node *page = given != NULL && given->kind == KIND_MEMBER ? node_first_child(given) : NULL;
    bool named = page != NULL && page->kind == KIND_DECLARATION_REFERENCE && page->referenced != NULL;
    struct text name = named ? dotted(scan->rows.arena, page->referenced->name, given->name) : text_of("first_page_only");
    struct page_row row = {call, "stated", name};
    add_row(scan, &row);
}

static void note_node(struct page_scan *scan, const struct trail *place)
{
    const struct node *node = place->node;
    if (node->kind == KIND_VARIABLE) {
        note_variable(scan, node);
    } else if (node->kind == KIND_DECLARATION_REFERENCE) {
        judge_reference(scan, place);
    } else if (node->kind == KIND_COMPOUND_LITERAL) {
        judge_literal(scan, place);
    } else if (is_statement(scan, node)) {
        note_statement(scan, node);
    }
}

static void walk(struct page_scan *scan, const struct trail *place)
{
    note_node(scan, place);
    for (size_t i = 0; place->node->kind != KIND_TYPE_TRAIT && i < place->node->inner_count; i++) {
        struct trail inner = {place->node->inner[i], i, place};
        if (node_has_content(inner.node)) {
            walk(scan, &inner);
        }
    }
}

static void judge_function(struct page_scan *scan, const struct node *body)
{
    struct trail place = {body, 0, NULL};
    scan->uses.count = 0;
    walk(scan, &place);
    const struct page_use *uses = scan->uses.items;
    for (size_t i = 0; i < scan->uses.count; i++) {
        report(scan, &uses[i]);
    }
}

static unsigned statement_of(const struct node *root)
{
    for (size_t i = 0; i < root->inner_count; i++) {
        const struct node *node = root->inner[i];
        if (node != NULL && node->kind == KIND_FUNCTION && text_is(node->name, "first_page_only") && is_written_by_gate(node)) {
            return node->identity;
        }
    }
    return NAME_NONE;
}

struct json_value *page_total_facts(struct unit_scan *unit)
{
    const struct node *root = unit->ast.root;
    struct page_scan scan;
    memset(&scan, 0, sizeof scan);
    scan.unit = unit;
    scan.rows.arena = unit->work.arena;
    scan.statement = statement_of(root);
    page_records_open(&scan.records, unit);
    bool wanted = scan.records.records.count > 0 || scan.statement != NAME_NONE;
    for (size_t i = 0; wanted && i < root->inner_count; i++) {
        const struct node *node = root->inner[i];
        const struct node *body = node != NULL && node->kind == KIND_FUNCTION ? node_body(node) : NULL;
        if (body != NULL && point_in_product(&node->location.expansion)) {
            judge_function(&scan, body);
        }
    }
    return fact_rows_unique_json(&scan.rows);
}
