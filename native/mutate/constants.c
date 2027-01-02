#include "constants.h"

#include "constant_value.h"
#include "embedded.h"
#include "file_io.h"
#include "header_paths.h"
#include "json_read.h"
#include "name_table.h"
#include "native_text.h"
#include "output_file.h"
#include "process.h"
#include "report.h"
#include "tool_error.h"

#include <stdio.h>

enum { MOST_VALUES = 4096, OPERANDS = 2 };

enum option_index { OPTION_SRC, OPTION_OUT, OPTION_PRODUCT_CELL, OPTION_PRODUCT_ROOT };

static const struct option_spec option_specs[] = {{"--src", OPTION_VALUE, 1, true},
                                                  {"--out", OPTION_VALUE, 1, true},
                                                  {"--product-cell", OPTION_VALUE, 1, true},
                                                  {"--product-root", OPTION_VALUE, 1, true}};
static const struct option_parser parser = {
    "tool.py", "usage: tool.py [-h] --src SRC --out OUT --product-cell PRODUCT_CELL --product-root PRODUCT_ROOT\n", option_specs, 4};

enum reach { REACH_NONE, REACH_FILE, REACH_BODY, REACHES };

struct collection {
    struct work work;
    struct arena *kept;
    struct header_place place;
    struct json_value *named;
    struct json_value *seen;
    struct list found[REACHES];
};

static void keep(struct collection *collection, enum reach reach, struct constant value)
{
    if (reach != REACH_NONE && value.known) {
        struct constant *kept = list_add(collection->kept, &collection->found[reach], sizeof *kept);
        *kept = value;
    }
}

static void keep_letters(struct collection *collection, enum reach reach, const struct ast_node *node)
{
    const struct json_value *value = ast_member(node->json, "value");
    if (!ast_is(node, "StringLiteral") || value == NULL || value->kind != JSON_STRING) {
        return;
    }
    for (size_t i = 1; i + 1 < value->string.length; i++) {
        bool escaped = value->string.bytes[i] == '\\';
        unsigned char letter = (unsigned char)value->string.bytes[i];
        keep(collection, reach, (struct constant){.known = !escaped, .magnitude = letter});
        i += escaped ? 1 : 0;
    }
}

static struct text identity_of(const struct ast_node *node, const char *key)
{
    const struct json_value *holder = key == NULL ? node->json : ast_member(node->json, key);
    const struct json_value *identity = holder == NULL || holder->kind != JSON_OBJECT ? NULL : ast_member(holder, "id");
    return identity != NULL && identity->kind == JSON_STRING ? identity->string : text_of("");
}

static void name_constant(struct collection *collection, const struct ast_node *node, struct constant value)
{
    struct buffer line;
    if (value.known) {
        buffer_start(&line, collection->work.arena);
        constant_write(&line, value);
        name_table_set(collection->work.arena, collection->named, identity_of(node, NULL), buffer_text(&line));
    }
}

static bool is_constant_object(const struct ast_node *node)
{
    const struct json_value *type = ast_member(node->json, "type");
    const struct json_value *written = type == NULL || type->kind != JSON_OBJECT ? NULL : ast_member(type, "qualType");
    return ast_is(node, "VarDecl") && written != NULL && written->kind == JSON_STRING && text_starts_with(written->string, text_of("const "));
}

static struct constant named_value(const struct collection *collection, const struct ast_node *node)
{
    const struct json_value *value = json_get(collection->named, identity_of(node, "referencedDecl"));
    return value == NULL ? (struct constant){.known = false} : constant_read(value->string);
}

static struct constant visit(struct collection *collection, const struct ast_node *node, enum reach reach);

static void visit_enumerators(struct collection *collection, const struct ast_node *node, enum reach reach)
{
    struct constant next = {.known = true};
    for (size_t i = 0; i < node->child_count; i++) {
        const struct ast_node *member = &node->children[i];
        if (!ast_is(member, "EnumConstantDecl")) {
            continue;
        }
        struct constant value = next;
        for (size_t j = 0; j < member->child_count; j++) {
            value = visit(collection, &member->children[j], reach);
        }
        name_constant(collection, member, value);
        keep(collection, reach, value);
        next = constant_beside(value, 1);
    }
}

static struct constant visit(struct collection *collection, const struct ast_node *node, enum reach reach)
{
    struct constant operands[OPERANDS] = {{.known = false}, {.known = false}};
    if (ast_is(node, "EnumDecl")) {
        visit_enumerators(collection, node, reach);
        return operands[0];
    }
    enum reach inner = reach != REACH_NONE && ast_is(node, "CompoundStmt") ? REACH_BODY : reach;
    struct constant last = {.known = false};
    for (size_t i = 0; i < node->child_count; i++) {
        last = visit(collection, &node->children[i], inner);
        if (i < OPERANDS) {
            operands[i] = last;
        }
    }
    if (is_constant_object(node)) {
        name_constant(collection, node, last);
    }
    struct constant value = ast_is(node, "DeclRefExpr") ? named_value(collection, node) : constant_of(node, operands);
    keep(collection, reach, value);
    keep_letters(collection, reach, node);
    return value;
}

static const struct json_value *declared_at(const struct ast_node *node)
{
    const struct json_value *place = ast_member(node->json, "loc");
    const struct json_value *expanded = place == NULL || place->kind != JSON_OBJECT ? NULL : ast_member(place, "expansionLoc");
    place = expanded == NULL ? place : expanded;
    return place != NULL && place->kind == JSON_OBJECT && ast_member(place, "offset") != NULL ? place : NULL;
}

static bool declares_in_headers_only(const struct ast_node *root)
{
    bool included = false;
    for (size_t i = 0; i < root->child_count; i++) {
        const struct json_value *place = declared_at(&root->children[i]);
        if (place != NULL && ast_member(place, "includedFrom") == NULL) {
            return false;
        }
        included = included || place != NULL;
    }
    return included;
}

static bool knows_source(const struct ast_reader *reader, const struct ast_node *root)
{
    return reader->main_seen || declares_in_headers_only(root);
}

static bool read_source(struct collection *collection, const struct embedded *embedded, struct text output)
{
    struct work work = collection->work;
    const struct json_value *ast = NULL;
    struct text source = native_text_decode(work.arena, embedded->source);
    if (!json_parse_shared_bytes(work.arena, output, &ast, work.failure)) {
        return false;
    }
    struct ast_reader *reader = arena_allocate(work.arena, sizeof *reader);
    struct ast_node *root = arena_allocate(work.arena, sizeof *root);
    *reader = (struct ast_reader){.work = work, .main = source, .data = embedded->data, .file = {"", 0}, .reads_fillers = true};
    ast_node_read(reader, ast, root);
    if (work.failure->raised || !knows_source(reader, root)) {
        return !work.failure->raised && tool_exit_literal(work, "tool.py: no location in the AST names the source; its constants cannot be read");
    }
    for (size_t i = 0; i < root->child_count; i++) {
        const struct text *file = root->children[i].file;
        bool counts = file != NULL && (text_equal(*file, source) || header_is_product(work.arena, &collection->place, *file));
        visit(collection, &root->children[i], counts ? REACH_FILE : REACH_NONE);
    }
    return !work.failure->raised;
}

static bool run_clang(struct work work, const struct embedded *embedded, const struct list *command, struct finished_process *finished)
{
    static const char *const dump[] = {"-Xclang", "-ast-dump=json", "-fsyntax-only"};
    struct list words = {NULL, 0, 0};
    for (size_t i = 0; i < command->count; i++) {
        list_add_text(work.arena, &words, list_text(command, i));
    }
    for (size_t i = 0; i < sizeof dump / sizeof dump[0]; i++) {
        list_add_text(work.arena, &words, text_of(dump[i]));
    }
    if (embedded->overlay != NULL) {
        list_add_text(work.arena, &words, text_of("-ivfsoverlay"));
        list_add_text(work.arena, &words, text_of(embedded->overlay));
    }
    list_add_text(work.arena, &words, text_of(embedded->source));
    return process_run(work, &words, finished);
}

static bool dump_source(struct collection *collection, struct embedded *embedded, const struct list *command)
{
    struct work work = collection->work;
    struct finished_process finished;
    if (!run_clang(work, embedded, command, &finished)) {
        return false;
    }
    if (finished.return_code != 0 && embedded->overlay != NULL) {
        embedded_read_whole(embedded);
        if (!run_clang(work, embedded, command, &finished)) {
            return false;
        }
    }
    fwrite(finished.errors.bytes, 1, finished.errors.length, stderr);
    bool dumped = finished.return_code == 0 || tool_exit_status(work, "tool.py: clang failed with status ", finished.return_code);
    return dumped && read_source(collection, embedded, finished.output);
}

static bool read_one(struct collection *collection, const char *source, const struct list *command)
{
    struct embedded embedded;
    bool read = embedded_open(collection->work, source, &embedded) && dump_source(collection, &embedded, command);
    return embedded_close(collection->work, &embedded) && read;
}

struct variant {
    bool opposite;
    bool above;
    bool below;
};

static const struct variant variants[] = {{false, false, false}, {false, true, false}, {false, false, true}, {true, false, false}};

static struct constant varied(struct constant value, const struct variant *variant)
{
    value.negative = variant->opposite ? !value.negative && value.magnitude > 0 : value.negative;
    value = variant->above ? constant_beside(value, 1) : value;
    return variant->below ? constant_beside(value, -1) : value;
}

static size_t write_values(struct collection *collection, struct buffer *out, const struct variant *variant, enum reach reach)
{
    const struct constant *values = collection->found[reach].items;
    struct arena *arena = collection->kept;
    size_t written = 0;
    for (size_t i = 0; i < collection->found[reach].count; i++) {
        struct constant value = varied(values[i], variant);
        struct buffer line;
        buffer_start(&line, arena);
        constant_write(&line, value);
        if (value.known && collection->seen->count < MOST_VALUES && name_table_add(arena, collection->seen, buffer_text(&line))) {
            buffer_add_text(out, buffer_text(&line));
            buffer_add_byte(out, '\n');
            written++;
        }
    }
    return written;
}

static void write_constants(struct collection *collection, const char *path)
{
    struct buffer out;
    size_t written = 0;
    buffer_start(&out, collection->kept);
    buffer_add_string(&out, "rigor-constants 1\n");
    for (size_t i = 0; i < sizeof variants / sizeof variants[0]; i++) {
        written += write_values(collection, &out, &variants[i], REACH_BODY);
        written += write_values(collection, &out, &variants[i], REACH_FILE);
    }
    buffer_add_string(&out, "end ");
    buffer_add_unsigned(&out, written);
    buffer_add_byte(&out, '\n');
    output_file_write(collection->kept, path, buffer_text(&out), collection->work.failure);
}

static void collect(struct collection *collection, const struct options *options, const struct list *command)
{
    struct arena *arena = collection->kept;
    collection->seen = json_new(arena, JSON_OBJECT);
    collection->place = header_place_at(arena, options_last(options, OPTION_PRODUCT_ROOT), options_last(options, OPTION_PRODUCT_CELL));
    for (size_t i = 0; i < options->count; i++) {
        arena_clear(collection->work.arena);
        collection->named = json_new(collection->work.arena, JSON_OBJECT);
        if (options->uses[i].option == OPTION_SRC && !read_one(collection, options->uses[i].values[0], command)) {
            return;
        }
    }
    write_constants(collection, options_last(options, OPTION_OUT));
}

int constants_run(struct work work, struct arguments arguments, const struct list *command)
{
    struct options options = {.arena = work.arena};
    enum options_outcome outcome = options_parse(&parser, arguments, &options);
    if (outcome != OPTIONS_PARSED) {
        return outcome == OPTIONS_HELP ? TOOL_DONE : TOOL_USAGE;
    }
    struct arena source;
    arena_open(&source);
    struct collection *collection = arena_allocate(work.arena, sizeof *collection);
    *collection = (struct collection){.work = {&source, work.failure}, .kept = work.arena};
    collect(collection, &options, command);
    int status = tool_error_report(work.arena, work.failure);
    arena_close(&source);
    return status;
}
