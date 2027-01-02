#include "c_types.h"

#include "pytext.h"

#include <stdlib.h>
#include <string.h>

struct record_types {
    struct list types;
    size_t definitions;
};

static unsigned type_name(struct c_types *types, struct text type)
{
    return names_add(types->names, type);
}

static void add_type(struct arena *arena, struct list *types, unsigned type)
{
    unsigned *slot = list_add(arena, types, sizeof *slot);
    *slot = type;
}

static void add_types(struct arena *arena, struct list *types, const struct list *added)
{
    const unsigned *items = added->items;
    for (size_t i = 0; i < added->count; i++) {
        add_type(arena, types, items[i]);
    }
}

void c_type_add_all(struct c_types *types, struct list *into, const struct list *added)
{
    add_types(types->work.arena, into, added);
}

static bool is_unnamed_record(const struct node *node)
{
    return node->kind == KIND_RECORD && node->name.length == 0 && node_is(node, NODE_COMPLETE);
}

static void add_unread(struct c_types *types, struct list *read)
{
    add_type(types->work.arena, read, type_name(types, text_of("")));
}

static void add_member(struct c_types *types, struct list *members, const struct node *field, const struct node *record)
{
    struct arena *arena = types->work.arena;
    struct type_member *member = list_add(arena, members, sizeof *member);
    if (record == NULL) {
        member->type = type_name(types, field->type);
        add_type(arena, &member->types, member->type);
        return;
    }
    member->is_record = true;
    struct list nested = c_type_members(types, record);
    const struct type_member *items = nested.items;
    for (size_t i = 0; i < nested.count; i++) {
        add_types(arena, &member->types, &items[i].types);
    }
    if (nested.count == 0) {
        add_unread(types, &member->types);
    }
}

static bool same_point(const struct point *left, const struct point *right)
{
    return left->file == right->file && left->offset == right->offset;
}

static bool starts_member(const struct node *record, const struct node *field)
{
    const struct spot *start = &record->begin;
    return start->present && same_point(&start->spelling, &field->begin.spelling) && same_point(&start->expansion, &field->begin.expansion);
}

struct found_record {
    const struct node *record;
    size_t count;
};

static void note_found(struct found_record *found, const struct node *record)
{
    found->record = record;
    found->count++;
}

static const struct node *member_record(struct c_types *types, const struct node *parent, const struct node *field)
{
    struct found_record placed = {NULL, 0};
    struct found_record started = {NULL, 0};
    struct text written = c_type_unnamed_place(field->type);
    if (written.length == 0 || !c_type_is_unnamed_record(types, field->type)) {
        return NULL;
    }
    for (size_t i = 0; i < parent->inner_count; i++) {
        const struct node *child = parent->inner[i];
        if (child != NULL && is_unnamed_record(child) && text_equal(c_type_node_place(types->work.arena, child), written)) {
            note_found(&placed, child);
            if (starts_member(child, field)) {
                note_found(&started, child);
            }
        }
    }
    const struct found_record *only = placed.count == 1 ? &placed : &started;
    return only->count == 1 ? only->record : NULL;
}

struct list c_type_members(struct c_types *types, const struct node *record)
{
    struct list members = {NULL, 0, 0};
    for (size_t i = 0; i < record->inner_count; i++) {
        const struct node *child = record->inner[i];
        if (child == NULL || node_is(child, NODE_EMPTY)) {
            struct type_member *member = list_add(types->work.arena, &members, sizeof *member);
            add_unread(types, &member->types);
        } else if (child->kind == KIND_FIELD) {
            add_member(types, &members, child, member_record(types, record, child));
        }
    }
    return members;
}

static void note_typedef(struct c_types *types, const struct node *node)
{
    if (!starts_alphabetic(node->name) && node->name.bytes[0] != '_') {
        return;
    }
    unsigned name = type_name(types, node->name);
    unsigned written = node->type.bytes == NULL ? NAME_NONE : type_name(types, node->type);
    if (!id_map_add(types->work.arena, &types->typedefs, name, written)) {
        unsigned *known = id_map_value(&types->typedefs, name);
        *known = *known == written ? written : NAME_NONE;
    }
}

static struct list *indexed_types(struct c_types *types, struct id_map *index, unsigned name)
{
    struct arena *arena = types->work.arena;
    if (id_map_add(arena, index, name, (unsigned)types->records.count)) {
        list_add(arena, &types->records, sizeof(struct record_types));
    }
    struct record_types *records = types->records.items;
    return &records[*id_map_value(index, name)].types;
}

static void note_members(struct c_types *types, struct id_map *index, unsigned name, const struct node *node)
{
    struct list members = c_type_members(types, node);
    struct list *known = indexed_types(types, index, name);
    const struct type_member *items = members.items;
    for (size_t i = 0; i < members.count; i++) {
        add_types(types->work.arena, known, &items[i].types);
    }
}

static void note_record(struct c_types *types, const struct node *node)
{
    struct buffer key;
    buffer_start(&key, types->work.arena);
    buffer_add_text(&key, node->tag.bytes == NULL ? text_of("struct") : node->tag);
    buffer_add_byte(&key, ' ');
    buffer_add_text(&key, node->name);
    unsigned name = type_name(types, buffer_text(&key));
    note_members(types, &types->record_index, name, node);
    struct record_types *records = types->records.items;
    records[*id_map_value(&types->record_index, name)].definitions++;
}

static void note_placed_record(struct c_types *types, const struct node *record, const struct node *next)
{
    struct text place = is_unnamed_record(record) ? c_type_unnamed_place(next->type) : (struct text){NULL, 0};
    if (place.length > 0) {
        note_members(types, &types->unnamed_index, type_name(types, place), record);
    }
}

static bool may_name_record(const struct node *node)
{
    struct text type = node->type;
    struct text name = node->name;
    bool record = text_starts_with(type, text_of("struct ")) || text_starts_with(type, text_of("union "));
    bool longer = node->kind == KIND_TYPEDEF && name.length > 0 && type.length > name.length;
    return record && longer && text_ends_with(type, name) && type.bytes[type.length - name.length - 1] == ' ';
}

static const struct node *type_declaration(const struct node *node)
{
    const struct node *type = node_first_child(node);
    while (type != NULL && type->declaration == NULL) {
        type = node_first_child(type);
    }
    return type == NULL ? NULL : type->declaration;
}

static const struct node *earlier_record(const struct node *parent, size_t place, unsigned identity)
{
    for (size_t i = place; identity != NAME_NONE && i > 0; i--) {
        const struct node *sibling = parent->inner[i - 1];
        if (sibling != NULL && is_unnamed_record(sibling) && sibling->identity == identity) {
            return sibling;
        }
    }
    return NULL;
}

static void note_named_record(struct c_types *types, const struct node *parent, size_t place)
{
    const struct node *node = parent->inner[place];
    if (!may_name_record(node)) {
        return;
    }
    const struct node *declaration = type_declaration(node);
    if (declaration != NULL && declaration->name.length > 0) {
        return;
    }
    const struct node *record = declaration == NULL ? NULL : earlier_record(parent, place, declaration->identity);
    unsigned name = type_name(types, node->type);
    if (record != NULL) {
        note_members(types, &types->unnamed_index, name, record);
    } else {
        add_unread(types, indexed_types(types, &types->unnamed_index, name));
    }
}

static void note_node(struct c_types *types, const struct node *node)
{
    if (node->kind == KIND_TYPEDEF && node->name.length > 0) {
        note_typedef(types, node);
    } else if (node->kind == KIND_RECORD && node->name.length > 0 && node_is(node, NODE_COMPLETE)) {
        note_record(types, node);
    } else if (node->kind == KIND_VARIABLE && node->name.length > 0) {
        c_type_note_variable(types, node);
    }
}

static void note_types(struct c_types *types, const struct node *node)
{
    note_node(types, node);
    for (size_t i = 0; i < node->inner_count; i++) {
        if (node->inner[i] != NULL) {
            note_types(types, node->inner[i]);
            note_named_record(types, node, i);
            if (i + 1 < node->inner_count && node->inner[i + 1] != NULL) {
                note_placed_record(types, node->inner[i], node->inner[i + 1]);
            }
        }
    }
}

static bool defines_bool(const struct node *root)
{
    for (size_t i = 0; i < root->inner_count; i++) {
        const struct node *child = root->inner[i];
        if (child != NULL && child->kind == KIND_TYPEDEF && text_is(child->name, "bool")) {
            return true;
        }
    }
    return false;
}

static void note_own_bool(struct c_types *types, const struct node *root)
{
    unsigned *written = id_map_value(&types->typedefs, type_name(types, text_of("bool")));
    if (written != NULL) {
        type_vocabulary_keep_bool(&types->vocabulary);
        *written = defines_bool(root) ? *written : NAME_NONE;
    }
}

void c_types_open(struct c_types *types, struct unit_files *files, struct node *root)
{
    memset(types, 0, sizeof *types);
    types->work = files->work;
    types->names = files->names;
    type_vocabulary_open(&types->vocabulary, types->names);
    note_types(types, root);
    note_own_bool(types, root);
}

struct named_type {
    struct text spelling;
    unsigned name;
};

static int compare_types(const void *left, const void *right)
{
    const struct named_type *first = left;
    const struct named_type *second = right;
    return text_compare(first->spelling, second->spelling);
}

struct type_set type_set_of(struct c_types *types, const struct list *found)
{
    struct arena *arena = types->work.arena;
    const unsigned *items = found->items;
    struct named_type *named = arena_allocate(arena, found->count * sizeof *named);
    struct type_set set = {true, arena_allocate(arena, found->count * sizeof *set.items), 0};
    for (size_t i = 0; i < found->count; i++) {
        named[i].name = items[i];
        named[i].spelling = names_spelling(types->names, items[i]);
    }
    if (found->count > 1) {
        qsort(named, found->count, sizeof *named, compare_types);
    }
    for (size_t i = 0; i < found->count; i++) {
        if (i == 0 || named[i].name != named[i - 1].name) {
            set.items[set.count++] = named[i].name;
        }
    }
    return set;
}

struct type_set type_set_join(struct c_types *types, const struct type_set *left, const struct type_set *right)
{
    struct list both = {NULL, 0, 0};
    struct list parts[] = {{left->items, left->count, left->count}, {right->items, right->count, right->count}};
    add_types(types->work.arena, &both, &parts[0]);
    add_types(types->work.arena, &both, &parts[1]);
    return type_set_of(types, &both);
}

struct type_set c_type_functions(struct c_types *types, struct text type)
{
    const struct type_facts *facts = c_type_shape(types, type_name(types, type));
    struct list found = {NULL, 0, 0};
    if (facts->shape == SHAPE_FUNCTION) {
        add_type(types->work.arena, &found, facts->shape_name);
    }
    struct type_set set = type_set_of(types, &found);
    set.known = facts->shape != SHAPE_UNKNOWN;
    return set;
}

bool type_tokens_equal(const struct type_tokens *left, const struct type_tokens *right)
{
    bool same = left->known == right->known && left->count == right->count;
    return same && (left->count == 0 || memcmp(left->items, right->items, left->count * sizeof *left->items) == 0);
}

unsigned c_type_record_name(struct c_types *types, unsigned word, unsigned tag)
{
    unsigned parts[] = {word, tag};
    const struct type_tokens named = {parts, 2, true};
    return type_name(types, tokens_joined(&types->vocabulary, types->work.arena, &named));
}

static bool is_one_record(struct c_types *types, unsigned word, unsigned tag)
{
    unsigned name = c_type_record_name(types, word, tag);
    const struct record_types *records = types->records.items;
    const unsigned *index = id_map_value(&types->record_index, name);
    return index == NULL || (records[*index].definitions == 1 && !id_map_has(&types->unnamed_index, name));
}

bool c_type_is_same(struct c_types *types, const struct type_tokens *left, const struct type_tokens *right)
{
    const unsigned *words = types->vocabulary.words;
    bool same = left->known && type_tokens_equal(left, right) && find_mark(&types->vocabulary, left, MARK_UNNAMED) == left->count;
    for (size_t i = 0; same && i + 1 < left->count; i++) {
        if (left->items[i] == words[WORD_STRUCT] || left->items[i] == words[WORD_UNION]) {
            same = is_one_record(types, left->items[i], left->items[i + 1]);
        }
    }
    return same;
}

bool c_type_add_members(struct c_types *types, unsigned record, struct list *members)
{
    const struct id_map *indexes[] = {&types->record_index, &types->unnamed_index};
    const struct record_types *records = types->records.items;
    size_t found = 0;
    size_t read = 0;
    for (size_t i = 0; i < sizeof indexes / sizeof indexes[0]; i++) {
        const unsigned *index = id_map_value(indexes[i], record);
        if (index != NULL) {
            add_types(types->work.arena, members, &records[*index].types);
            found++;
            read += records[*index].types.count > 0 ? 1 : 0;
        }
    }
    return found > 0 && read == found;
}

static const unsigned *record_of(struct c_types *types, const struct type_facts *facts, unsigned type)
{
    if (facts->shape == SHAPE_RECORD) {
        const unsigned *index = id_map_value(&types->record_index, facts->shape_name);
        return index != NULL ? index : id_map_value(&types->unnamed_index, facts->shape_name);
    }
    struct text place = c_type_unnamed_place(names_spelling(types->names, type));
    return place.length == 0 || facts->shape != SHAPE_UNNAMED_RECORD ? NULL : id_map_value(&types->unnamed_index, type_name(types, place));
}

struct record_walk {
    struct list pending;
    struct id_map seen;
};

static bool holds_in(struct c_types *types, struct record_walk *walk, unsigned type, unsigned record)
{
    const struct type_facts *facts = c_type_shape(types, type);
    if (facts->shape == SHAPE_RECORD && facts->shape_name == record) {
        return true;
    }
    struct list named = c_type_typedef_types(types, type);
    struct list unwrapped = c_type_typeof_types(types, type);
    add_types(types->work.arena, &walk->pending, &named);
    add_types(types->work.arena, &walk->pending, &unwrapped);
    const unsigned *index = record_of(types, facts, type);
    if (index != NULL && id_map_add(types->work.arena, &walk->seen, *index, 0)) {
        const struct record_types *records = types->records.items;
        add_types(types->work.arena, &walk->pending, &records[*index].types);
    }
    return false;
}

struct list c_type_record_types(struct c_types *types, struct text type)
{
    struct list named = {NULL, 0, 0};
    struct list none = {NULL, 0, 0};
    add_type(types->work.arena, &named, type_name(types, type));
    struct list written = c_type_typedef_types(types, type_name(types, type));
    add_types(types->work.arena, &named, &written);
    for (size_t i = 0; i < named.count; i++) {
        const unsigned *names = named.items;
        const unsigned *index = record_of(types, c_type_shape(types, names[i]), names[i]);
        if (index != NULL) {
            const struct record_types *records = types->records.items;
            return records[*index].types;
        }
    }
    return none;
}

bool c_type_holds_record(struct c_types *types, struct text type, struct text record)
{
    struct record_walk walk = {{NULL, 0, 0}, {{NULL, 0, 0}, NULL, 0}};
    struct id_map visited = {{NULL, 0, 0}, NULL, 0};
    unsigned wanted = type_name(types, record);
    if (type.length > 0) {
        add_type(types->work.arena, &walk.pending, type_name(types, type));
    }
    for (size_t i = 0; i < walk.pending.count; i++) {
        const unsigned *pending = walk.pending.items;
        bool fresh = id_map_add(types->work.arena, &visited, pending[i], 0);
        if (fresh && holds_in(types, &walk, pending[i], wanted)) {
            return true;
        }
    }
    return false;
}
