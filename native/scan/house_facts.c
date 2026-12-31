#include "house_facts.h"

#include "directives.h"
#include "pytext.h"
#include "sites.h"
#include "tokens.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

struct dir_item {
    long long line;
    struct text name, rest;
};

struct house_entry {
    struct text file;
    long long line;
    const char *kind;
    struct text name;
};

struct house_state {
    struct arena *arena;
    struct list rows;
    struct text file;
    struct list dirs;
    struct buffer current;
    long long line, first_tok, last_tok;
};

struct param_item {
    struct text func, name, module;
    size_t place;
};

bool house_wants_file(const struct unit_file *file)
{
    return file != NULL && !file->system && !file->gate && file->vendor_library.length == 0;
}

static bool is_word_edge(struct text line, size_t offset)
{
    return offset == line.length || (!isalnum((unsigned char)line.bytes[offset]) && line.bytes[offset] != '_');
}

static struct text keep_text(struct arena *arena, struct text value)
{
    return value.length == 0 ? text_of("") : (struct text){arena_copy(arena, value.bytes, value.length), value.length};
}

static void add_entry(struct house_state *state, struct house_entry entry)
{
    struct house_entry *slot = list_add(state->arena, &state->rows, sizeof *slot);
    *slot = entry;
}

static void scan_pragmas(struct house_state *state, struct text line)
{
    struct text needle = text_of("_Pragma");
    for (size_t place = text_find(line, needle, 0); place < line.length; place = text_find(line, needle, place + needle.length)) {
        if ((place == 0 || is_word_edge(line, place - 1)) && is_word_edge(line, place + needle.length)) {
            add_entry(state, (struct house_entry){state->file, state->line, "macro", needle});
        }
    }
}

static bool is_ascii_blank_only(struct text line)
{
    for (size_t index = 0; index < line.length; index++) {
        char byte = line.bytes[index];
        if (byte != ' ' && byte != '\t' && byte != '\r') {
            return false;
        }
    }
    return true;
}

static void close_line(struct house_state *state)
{
    struct text line = buffer_text(&state->current);
    struct text body;
    if (!is_ascii_blank_only(line)) {
        if (directive_body(line, &body)) {
            size_t length = identifier_length(body, 0);
            struct dir_item *item = list_add(state->arena, &state->dirs, sizeof *item);
            *item = (struct dir_item){state->line, keep_text(state->arena, text_slice(body, 0, length)),
                                      keep_text(state->arena, pytext_strip(text_from(body, length)))};
        } else {
            state->first_tok = state->first_tok == 0 ? state->line : state->first_tok;
            state->last_tok = state->line;
            if (line.length >= 7) {
                scan_pragmas(state, line);
            }
        }
    }
    state->current.length = 0;
    state->line = 0;
}

static bool guard_matches(const struct dir_item *dirs, size_t count)
{
    struct text name = dirs[0].rest;
    bool ident = name.length > 0 && (isalpha((unsigned char)name.bytes[0]) || name.bytes[0] == '_') && identifier_length(name, 0) == name.length;
    bool top = ident && text_is(dirs[0].name, "ifndef") && text_is(dirs[1].name, "define") && text_equal(dirs[1].rest, name);
    return top && text_is(dirs[count - 1].name, "endif") && dirs[count - 1].rest.length == 0;
}

static bool has_guard(const struct house_state *state)
{
    const struct dir_item *dirs = state->dirs.items;
    size_t count = state->dirs.count;
    if (!text_ends_with(state->file, text_of(".h")) || count < 3 || !guard_matches(dirs, count)) {
        return false;
    }
    return state->first_tok == 0 || (dirs[1].line < state->first_tok && state->last_tok < dirs[count - 1].line);
}

static void emit_directives(struct house_state *state)
{
    const struct dir_item *dirs = state->dirs.items;
    size_t count = state->dirs.count;
    bool guarded = has_guard(state);
    for (size_t index = 0; index < count; index++) {
        if ((!guarded || (index >= 2 && index + 1 < count)) && !text_is(dirs[index].name, "include")) {
            struct text name = dirs[index].name.length > 0 ? dirs[index].name : text_of("#");
            add_entry(state, (struct house_entry){state->file, dirs[index].line, "macro", name});
        }
    }
}

static void add_space(struct buffer *current)
{
    if (current->length == 0 || current->bytes[current->length - 1] != ' ') {
        buffer_add_byte(current, ' ');
    }
}

struct house_state *house_open(struct arena *arena)
{
    struct house_state *state = arena_allocate(arena, sizeof *state);
    memset(state, 0, sizeof *state);
    state->arena = arena;
    buffer_start(&state->current, arena);
    return state;
}

void house_begin_file(struct house_state *house, struct text shown)
{
    house->file = shown;
    house->dirs.count = 0;
    house->current.length = 0;
    house->line = 0;
    house->first_tok = 0;
    house->last_tok = 0;
}

void house_take_piece(void *raw, const struct piece *piece)
{
    struct house_state *state = raw;
    state->line = state->line == 0 ? (long long)piece->line : state->line;
    if (piece->kind == PIECE_NEWLINE) {
        close_line(state);
        return;
    }
    if (piece->kind == PIECE_COMMENT) {
        struct text name = text_of(piece->text.bytes[1] == '/' ? "//" : "/* */");
        add_entry(state, (struct house_entry){state->file, (long long)piece->line, "comment", name});
        add_space(&state->current);
    } else if (piece->kind == PIECE_LITERAL) {
        state->first_tok = state->first_tok == 0 ? (long long)piece->line : state->first_tok;
        state->last_tok = (long long)piece->line;
        add_space(&state->current);
    } else {
        buffer_add_text(&state->current, piece->text);
    }
}

void house_end_file(struct house_state *house)
{
    if (house->line != 0) {
        close_line(house);
    }
    emit_directives(house);
}

struct type_item {
    const struct node *node;
    bool shaped;
};

static bool is_array_type(enum node_kind kind)
{
    return kind == KIND_CONSTANT_ARRAY_TYPE || kind == KIND_INCOMPLETE_ARRAY_TYPE || kind == KIND_VARIABLE_ARRAY_TYPE;
}

static bool is_shape_type(enum node_kind kind)
{
    return kind == KIND_POINTER_TYPE || kind == KIND_FUNCTION_PROTO_TYPE || kind == KIND_FUNCTION_NO_PROTO_TYPE || is_array_type(kind);
}

static bool is_wrapper_type(enum node_kind kind)
{
    return kind == KIND_ATOMIC_TYPE || kind == KIND_ATTRIBUTED_TYPE || kind == KIND_ELABORATED_TYPE || kind == KIND_PAREN_TYPE ||
           kind == KIND_QUAL_TYPE;
}

static const struct node *typedef_root_type(const struct node *typedef_node)
{
    for (size_t index = 0; index < typedef_node->inner_count; index++) {
        const struct node *child = typedef_node->inner[index];
        if (child != NULL && !node_is(child, NODE_ATTRIBUTE)) {
            return child;
        }
    }
    return NULL;
}

static const struct node *unwrap_type(const struct node *node)
{
    while (node != NULL && is_wrapper_type(node->kind)) {
        node = node_first_child(node);
    }
    return node;
}

static void push_type_children(struct arena *arena, struct list *stack, const struct node *node, bool shaped)
{
    for (size_t index = 0; index < node->inner_count; index++) {
        const struct node *child = node->inner[index];
        if (child != NULL && !node_is(child, NODE_ATTRIBUTE) && child->kind != KIND_TYPEDEF_TYPE) {
            struct type_item *slot = list_add(arena, stack, sizeof *slot);
            *slot = (struct type_item){child, shaped};
        }
    }
}

static const char *scan_type_nodes(struct arena *arena, const struct node *root)
{
    struct list stack = {NULL, 0, 0};
    struct type_item *start = list_add(arena, &stack, sizeof *start);
    *start = (struct type_item){root, false};
    while (stack.count > 0) {
        struct type_item item = ((const struct type_item *)stack.items)[--stack.count];
        if (item.node->kind == KIND_RECORD_TYPE && item.node->declaration != NULL && item.node->declaration->name.length == 0) {
            return item.shaped ? "pointer-or-array" : "untagged";
        }
        if (is_shape_type(item.node->kind) || is_wrapper_type(item.node->kind)) {
            push_type_children(arena, &stack, item.node, item.shaped || is_shape_type(item.node->kind));
        }
    }
    return NULL;
}

static const char *typedef_kind(struct arena *arena, const struct node *node)
{
    const struct node *root = typedef_root_type(node);
    const char *record = root != NULL ? scan_type_nodes(arena, root) : NULL;
    if (record != NULL) {
        return record;
    }
    const struct node *outer = unwrap_type(root);
    return outer != NULL && is_array_type(outer->kind) ? "array-typedef" : NULL;
}

static const char *node_house_kind(struct arena *arena, const struct node *child)
{
    if (child->kind == KIND_LABEL) {
        return child->name.length > 0 && child->name.length < 3 ? "label" : NULL;
    }
    return child->kind == KIND_TYPEDEF && !node_is(child, NODE_IMPLICIT) ? typedef_kind(arena, child) : NULL;
}

static void visit_node(struct unit_scan *scan, struct house_state *house, struct list *stack, const struct node *child)
{
    const struct node **slot = list_add(house->arena, stack, sizeof *slot);
    *slot = child;
    const struct spot *spot = child->location.present ? &child->location : &child->begin;
    const struct point *place = &spot->expansion;
    bool product = spot->present && place->line != NO_LINE && house_wants_file(place->file);
    const char *kind = product ? node_house_kind(house->arena, child) : NULL;
    if (kind != NULL) {
        add_entry(house, (struct house_entry){unit_files_show(scan->files, place->file), place->line, kind, child->name});
    }
}

static void scan_typedefs(struct unit_scan *scan, struct house_state *house)
{
    struct list stack = {NULL, 0, 0};
    const struct node **start = list_add(house->arena, &stack, sizeof *start);
    *start = scan->ast.root;
    while (stack.count > 0) {
        const struct node *node = ((const struct node *const *)stack.items)[--stack.count];
        for (size_t index = 0; index < node->inner_count; index++) {
            if (node->inner[index] != NULL) {
                visit_node(scan, house, &stack, node->inner[index]);
            }
        }
    }
}

static struct text module_of_path(struct text path)
{
    size_t slash = path.length;
    while (slash > 0 && path.bytes[slash - 1] != '/') {
        slash--;
    }
    struct text dir = slash == 0 ? text_of("") : text_slice(path, 0, slash - 1);
    if (text_is(dir, "src") || text_ends_with(dir, text_of("/src"))) {
        return text_slice(dir, 0, dir.length > 3 ? dir.length - 4 : 0);
    }
    if (text_is(dir, "tests") || text_ends_with(dir, text_of("/tests"))) {
        return text_slice(dir, 0, dir.length > 5 ? dir.length - 6 : 0);
    }
    return dir;
}

static void collect_header_params(struct unit_scan *scan, struct list *headers, const struct node *func)
{
    for (size_t index = 0, number = 0; index < func->inner_count; index++) {
        const struct node *child = func->inner[index];
        if (child == NULL || child->kind != KIND_PARAMETER) {
            continue;
        }
        if (child->location.present && house_wants_file(child->location.expansion.file) && child->name.length > 0 && child->name.length < 3) {
            struct text file = unit_files_show(scan->files, child->location.expansion.file);
            if (text_ends_with(file, text_of(".h"))) {
                struct param_item *slot = list_add(scan->work.arena, headers, sizeof *slot);
                *slot = (struct param_item){func->name, child->name, module_of_path(file), number};
            }
        }
        number++;
    }
}

struct list house_header_params(struct unit_scan *scan)
{
    struct list headers = {NULL, 0, 0};
    const struct node *root = scan->ast.root;
    for (size_t index = 0; index < root->inner_count; index++) {
        const struct node *child = root->inner[index];
        if (child != NULL && child->kind == KIND_FUNCTION && child->name.length > 0 && !node_is(child, NODE_IMPLICIT)) {
            collect_header_params(scan, &headers, child);
        }
    }
    return headers;
}

static size_t param_number(const struct node *func, size_t place)
{
    size_t number = 0;
    for (size_t index = 0; index < place; index++) {
        number += func->inner[index] != NULL && func->inner[index]->kind == KIND_PARAMETER ? 1 : 0;
    }
    return number;
}

bool house_param_fixed(struct unit_files *files, const struct list *headers, const struct node *func, size_t place)
{
    const struct node *param = func->inner[place];
    if (!param->location.present || !house_wants_file(param->location.expansion.file)) {
        return false;
    }
    size_t number = param_number(func, place);
    struct text module = module_of_path(unit_files_show(files, param->location.expansion.file));
    const struct param_item *items = headers->items;
    for (size_t index = 0; index < headers->count; index++) {
        bool same = items[index].place == number && text_equal(items[index].func, func->name);
        if (same && text_equal(items[index].name, param->name) && !text_equal(items[index].module, module)) {
            return true;
        }
    }
    return false;
}

static int compare_entry(const void *left, const void *right)
{
    const struct house_entry *first = left;
    const struct house_entry *second = right;
    int order = first->file.bytes == second->file.bytes ? 0 : text_compare(first->file, second->file);
    order = order != 0 ? order : (first->line > second->line) - (first->line < second->line);
    order = order != 0 ? order : strcmp(first->kind, second->kind);
    return order != 0 ? order : text_compare(first->name, second->name);
}

static bool same_entry(const struct house_entry *first, const struct house_entry *second)
{
    return (first->file.bytes == second->file.bytes || text_equal(first->file, second->file)) && first->line == second->line &&
           strcmp(first->kind, second->kind) == 0 && text_equal(first->name, second->name);
}

struct json_value *house_facts(struct unit_scan *scan, struct house_state *house)
{
    scan_typedefs(scan, house);
    struct house_entry *items = house->rows.items;
    if (house->rows.count > 1) {
        qsort(items, house->rows.count, sizeof *items, compare_entry);
    }
    struct json_value *array = json_new(house->arena, JSON_ARRAY);
    for (size_t index = 0; index < house->rows.count; index++) {
        if (index > 0 && same_entry(&items[index - 1], &items[index])) {
            continue;
        }
        struct site site = {items[index].file, items[index].line};
        struct json_value *fact = site_json(house->arena, &site);
        json_put_literal(house->arena, fact, "kind", json_literal(house->arena, items[index].kind));
        json_put_literal(house->arena, fact, "name", json_string(house->arena, items[index].name));
        json_append(house->arena, array, fact);
    }
    return array;
}
