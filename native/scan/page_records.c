#include "page_records.h"

#include "integer_shapes.h"
#include "macro_numbers.h"
#include "pycheck.h"
#include "pytext.h"

#include <string.h>

static bool is_byte(struct c_types *types, struct text element)
{
    static const char *const bytes[] = {"void", "char", "signed_char", "unsigned_char"};
    struct type_tokens tokens = c_type_tokens(types, element);
    for (size_t i = 0; tokens.known && tokens.count == 1 && i < sizeof bytes / sizeof bytes[0]; i++) {
        if (text_is(names_spelling(types->names, tokens.items[0]), bytes[i])) {
            return true;
        }
    }
    return false;
}

static bool holds_no_rows(struct c_types *types, const struct node *field)
{
    struct text type = pytext_strip(field->type);
    if (!text_ends_with(type, text_of("*")) || text_contains(type, "(")) {
        return false;
    }
    struct text element = pytext_strip(text_slice(type, 0, type.length - 1));
    bool nested = text_contains(element, "*");
    bool fixed = nested ? text_ends_with(element, text_of("const")) : text_starts_with(element, text_of("const "));
    return fixed || is_byte(types, element);
}

static bool is_number_named(struct c_types *types, const struct node *field, const struct name_list *names)
{
    for (size_t i = 0; i < names->count; i++) {
        if (text_is(field->name, names->names[i])) {
            return integer_shape_of(types, node_type(field)) != NULL;
        }
    }
    return false;
}

struct seen_fields {
    size_t count;
    bool other;
    struct page_record page;
};

static void note_field(struct c_types *types, const struct node *field, struct seen_fields *seen)
{
    static const char *const room_names[] = {"cap", "capacity", "room", "limit"};
    static const char *const total_names[] = {"matched", "total"};
    static const struct name_list rooms = {room_names, sizeof room_names / sizeof room_names[0]};
    static const struct name_list totals = {total_names, sizeof total_names / sizeof total_names[0]};
    if (holds_no_rows(types, field)) {
        seen->other = true;
    } else if (is_number_named(types, field, &rooms)) {
        seen->page.room = field->identity;
        seen->page.room_place = seen->count;
    } else if (is_number_named(types, field, &totals)) {
        seen->page.total = field->identity;
        seen->page.total_place = seen->count;
        seen->page.total_name = field->name;
    }
    seen->count++;
}

static bool read_page(struct c_types *types, const struct node *record, struct page_record *page)
{
    struct seen_fields seen;
    memset(&seen, 0, sizeof seen);
    for (size_t i = 0; i < record->inner_count; i++) {
        const struct node *field = record->inner[i];
        if (field != NULL && field->kind == KIND_FIELD) {
            note_field(types, field, &seen);
        }
    }
    *page = seen.page;
    return !seen.other && page->room != NAME_NONE && page->total != NAME_NONE;
}

static void note_record(struct page_records *pages, const struct node *record)
{
    struct unit_scan *scan = pages->scan;
    struct arena *arena = scan->work.arena;
    struct page_record page;
    bool wanted = node_is(record, NODE_COMPLETE) && node_is(record, NODE_STRUCT) && point_in_product(&record->location.expansion);
    if (!wanted || !read_page(&scan->types, record, &page)) {
        return;
    }
    unsigned slot = (unsigned)pages->records.count;
    struct page_record *kept = list_add(arena, &pages->records, sizeof *kept);
    *kept = page;
    id_map_add(arena, &pages->by_record, record->identity, slot);
    if (record->name.length > 0) {
        id_map_add(arena, &pages->by_type, names_add_joined(scan->files->names, "struct ", record->name), slot);
    }
}

static const unsigned *named_record(const struct page_records *pages, const struct node *definition)
{
    const unsigned *known = id_map_value(&pages->by_type, names_find(pages->scan->files->names, definition->type));
    const struct node *written = known == NULL ? node_first_child(definition) : NULL;
    bool plain = !text_contains(definition->type, "*") && !text_ends_with(definition->type, text_of("]"));
    while (plain && known == NULL && written != NULL) {
        const struct node *record = written->declaration;
        known = record == NULL ? NULL : id_map_value(&pages->by_record, record->identity);
        written = node_first_child(written);
    }
    return known;
}

static void note_typedef(struct page_records *pages, const struct node *definition)
{
    const unsigned *slot = named_record(pages, definition);
    if (slot != NULL) {
        id_map_add(pages->scan->work.arena, &pages->by_type, names_add(pages->scan->files->names, definition->name), *slot);
    }
}

void page_records_open(struct page_records *pages, struct unit_scan *scan)
{
    const struct node *root = scan->ast.root;
    memset(pages, 0, sizeof *pages);
    pages->scan = scan;
    for (size_t i = 0; i < root->inner_count; i++) {
        const struct node *node = root->inner[i];
        if (node != NULL && node->kind == KIND_RECORD) {
            note_record(pages, node);
        } else if (node != NULL && node->kind == KIND_TYPEDEF && pages->records.count > 0) {
            note_typedef(pages, node);
        }
    }
}

const struct page_record *page_record_of(const struct page_records *pages, struct text type)
{
    const unsigned *slot = id_map_value(&pages->by_type, names_find(pages->scan->files->names, type));
    const struct page_record *records = pages->records.items;
    return slot == NULL ? NULL : &records[*slot];
}
