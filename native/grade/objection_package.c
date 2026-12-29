#include "objection_package.h"

#include "buckfiles.h"
#include "buffer.h"
#include "file_io.h"
#include "json_write.h"
#include "packages.h"
#include "pyast.h"
#include "pycheck.h"
#include "tree_daemon.h"

#include <string.h>

struct dep_builder {
    const struct grading *grading;
    struct buffer out;
    struct text package;
    bool first;
};

struct dep_query {
    const struct grading *grading;
    struct text package;
    struct text basename;
    struct text *deps;
};

static bool identifier_letter(unsigned char value)
{
    return (value >= 'A' && value <= 'Z') || (value >= 'a' && value <= 'z') || value == '_';
}

static bool identifier_part(unsigned char value)
{
    return identifier_letter(value) || (value >= '0' && value <= '9');
}

static size_t skip_line(struct text source, size_t position)
{
    while (position < source.length && source.bytes[position] != '\n') {
        position++;
    }
    return position;
}

static size_t skip_block(struct text source, size_t position)
{
    position += 2;
    while (position + 1 < source.length && !(source.bytes[position] == '*' && source.bytes[position + 1] == '/')) {
        position++;
    }
    return position + 1 < source.length ? position + 2 : source.length;
}

static size_t skip_quoted(struct text source, size_t position)
{
    char quote = source.bytes[position++];
    while (position < source.length && source.bytes[position] != quote) {
        position += source.bytes[position] == '\\' ? 2 : 1;
    }
    return position < source.length ? position + 1 : position;
}

static size_t skip_noise(struct text source, size_t position)
{
    if (source.bytes[position] == '"' || source.bytes[position] == '\'') {
        return skip_quoted(source, position);
    }
    if (source.bytes[position] == '/' && position + 1 < source.length && source.bytes[position + 1] == '/') {
        return skip_line(source, position + 2);
    }
    if (source.bytes[position] == '/' && position + 1 < source.length && source.bytes[position + 1] == '*') {
        return skip_block(source, position);
    }
    return position;
}

static size_t word_end(struct text source, size_t position)
{
    while (position < source.length && identifier_part((unsigned char)source.bytes[position])) {
        position++;
    }
    return position;
}

bool objection_function_mentioned(struct text source, struct text function)
{
    size_t position = 0;
    while (position < source.length) {
        size_t skipped = skip_noise(source, position);
        if (skipped != position) {
            position = skipped;
        } else if (identifier_letter((unsigned char)source.bytes[position])) {
            size_t end = word_end(source, position);
            if (end - position == function.length &&
                memcmp(source.bytes + position, function.bytes, function.length) == 0) {
                return true;
            }
            position = end;
        } else {
            position++;
        }
    }
    return false;
}

static const struct py_node *keyword_of(const struct py_node *call, const char *name)
{
    for (size_t i = 0; i < buck_keyword_count(call); i++) {
        const struct py_node *keyword = buck_keyword_at(call, i);
        if (keyword->has_text && text_is(keyword->text, name)) {
            return keyword->items[0];
        }
    }
    return NULL;
}

static const struct py_node *call_name(const struct py_node *statement)
{
    if (statement->kind != PY_EXPR || statement->count == 0) {
        return NULL;
    }
    const struct py_node *call = statement->items[0];
    if (call->kind != PY_CALL || call->count == 0 || call->items[0]->kind != PY_NAME ||
        !text_is(call->items[0]->text, "c_promise")) {
        return NULL;
    }
    return call;
}

static bool list_contains(const struct py_node *list, struct text name)
{
    bool found = false;
    for (size_t i = 0; list != NULL && list->kind == PY_LIST && i < list->count; i++) {
        const struct py_node *item = list->items[i];
        found = found || (item->kind == PY_CONSTANT && item->detail == PY_CONSTANT_STR && text_equal(item->text, name));
    }
    return found;
}

static bool label_safe(struct text label)
{
    static const char allowed[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_./:+-";
    for (size_t i = 0; i < label.length; i++) {
        if (label.bytes[i] == '\0' || strchr(allowed, label.bytes[i]) == NULL) {
            return false;
        }
    }
    return label.length > 0;
}

static bool add_dependency(struct dep_builder *builder, struct text raw)
{
    if (!label_safe(raw)) {
        return grading_refuse(builder->grading, "the promise target has an odd dependency label", text_of(""));
    }
    buffer_add_string(&builder->out, builder->first ? "\"" : ", \"");
    builder->first = false;
    if (raw.length > 0 && raw.bytes[0] == ':') {
        buffer_add_text(&builder->out, builder->grading->options.cell);
        buffer_add_string(&builder->out, "//");
        buffer_add_text(&builder->out, builder->package);
        buffer_add_byte(&builder->out, ':');
        buffer_add(&builder->out, raw.bytes + 1, raw.length - 1);
    } else if (text_starts_with(raw, text_of("//"))) {
        buffer_add_text(&builder->out, builder->grading->options.cell);
        buffer_add_text(&builder->out, raw);
    } else {
        buffer_add_text(&builder->out, raw);
    }
    buffer_add_byte(&builder->out, '"');
    return true;
}

static bool add_target_deps(struct dep_builder *builder, const struct py_node *call)
{
    const struct py_node *list = keyword_of(call, "deps");
    for (size_t j = 0; list != NULL && list->kind == PY_LIST && j < list->count; j++) {
        const struct py_node *item = list->items[j];
        if (item->kind != PY_CONSTANT || item->detail != PY_CONSTANT_STR) {
            return grading_refuse(builder->grading, "the promise target has an odd dependency label", text_of(""));
        }
        if (!add_dependency(builder, item->text)) {
            return false;
        }
    }
    return true;
}

static bool collect_deps(const struct py_node *module, struct dep_query *query)
{
    struct dep_builder builder = {query->grading, {NULL, NULL, 0, 0}, query->package, true};
    buffer_start(&builder.out, query->grading->arena);
    size_t matches = 0;
    for (size_t i = 0; i < module->count; i++) {
        const struct py_node *call = call_name(module->items[i]);
        bool is_match = call != NULL && list_contains(keyword_of(call, "srcs"), query->basename);
        if (!is_match) {
            continue;
        }
        matches++;
        if (!add_target_deps(&builder, call)) {
            return false;
        }
    }
    if (matches != 1) {
        return grading_refuse(query->grading, "no single c_promise target names the promise file", query->basename);
    }
    buffer_add_string(&builder.out, builder.first ? "\"gate//ctest:ctest\"" : ", \"gate//ctest:ctest\"");
    *query->deps = buffer_text(&builder.out);
    return true;
}

static struct text dirname_of(struct text path)
{
    size_t position = path.length;
    while (position > 0 && path.bytes[position - 1] != '/') {
        position--;
    }
    return (struct text){path.bytes, position > 0 ? position - 1 : 0};
}

static const char *buck_path(struct arena *arena, const struct grading *grading, const char *tree, struct text package)
{
    struct buffer path;
    buffer_start(&path, arena);
    buffer_add_text(&path, text_of(tree_path(grading, tree, "")));
    buffer_add_byte(&path, '/');
    buffer_add_text(&path, grading->options.cell);
    buffer_add_byte(&path, '/');
    buffer_add_text(&path, package);
    buffer_add_string(&path, "/BUCK");
    return path.bytes;
}

bool objection_package_deps(const struct grading *grading, const char *tree, struct text promise_path, struct text *deps)
{
    struct arena *arena = grading->arena;
    struct text package = dirname_of(promise_path);
    struct text basename = text_after_last(promise_path, '/');
    struct text bytes;
    if (!file_read(arena, buck_path(arena, grading, tree, package), &bytes, grading->failure)) {
        return false;
    }
    struct py_node *module = NULL;
    size_t deep = 0;
    if (py_parse(arena, bytes, &module, &deep) != PY_PARSE_OK) {
        return grading_refuse(grading, "cannot read the promise package BUCK", text_of(""));
    }
    struct dep_query query = {grading, package, basename, deps};
    return collect_deps(module, &query);
}

static bool write_package(const struct grading *grading, const char *tree, const char *name, struct text data)
{
    struct package_files package = {grading, tree, "objection"};
    return packages_write_file(&package, name, data);
}

static bool harness_of(const struct grading *grading, const struct objection_package *package, const struct json_value *given,
                       struct text *source)
{
    struct objection chosen = {package->objection.path, package->objection.function, given};
    struct objection_harness harness = {&chosen, text_of(""), package->promise_source};
    struct objection_problem problem;
    if (objection_harness_source(grading->arena, &harness, source, &problem)) {
        return true;
    }
    return grading_refuse(grading, "cannot write the objection check: ", problem.message);
}

static bool write_sources(const struct grading *grading, const struct objection_package *package, struct text *empty,
                          struct text *real)
{
    struct json_value *nothing = json_new(grading->arena, JSON_OBJECT);
    if (!harness_of(grading, package, nothing, empty) || !harness_of(grading, package, package->objection.given, real)) {
        return false;
    }
    return write_package(grading, package->tree, "empty.c", *empty) &&
           write_package(grading, package->tree, "wrapper.c", *real);
}

static struct text check_buck(struct arena *arena, struct text deps)
{
    struct buffer out;
    buffer_start(&out, arena);
    buffer_add_string(&out, "load(\"@gate//rules:c.bzl\", \"c_library\")\n");
    buffer_add_string(&out, "c_library(name = \"empty\", srcs = [\"empty.c\"], deps = [");
    buffer_add_text(&out, deps);
    buffer_add_string(&out, "])\n");
    buffer_add_string(&out, "c_library(name = \"real\", srcs = [\"wrapper.c\"], deps = [");
    buffer_add_text(&out, deps);
    buffer_add_string(&out, "])\n");
    return buffer_text(&out);
}

bool objection_package_check(const struct grading *grading, const char *tree, const struct objection_package *package)
{
    struct text empty;
    struct text real;
    return write_sources(grading, package, &empty, &real) &&
           write_package(grading, tree, "BUCK", check_buck(grading->arena, package->deps));
}

static struct text run_buck(struct arena *arena, const struct objection_package *package)
{
    struct buffer out;
    buffer_start(&out, arena);
    buffer_add_string(&out, "load(\"@gate//rules:c.bzl\", \"c_binary\")\n");
    buffer_add_string(&out, "load(\"@gate//rules:objection.bzl\", \"objection_run\")\n");
    buffer_add_string(&out, "c_binary(name = \"wrapper\", srcs = [\"wrapper.c\"], deps = [");
    buffer_add_text(&out, package->deps);
    buffer_add_string(&out, "])\n");
    buffer_add_string(&out, "objection_run(name = \"result\", wrapper = \":wrapper\", nonce = \"");
    buffer_add_text(&out, package->nonce);
    buffer_add_string(&out, "\")\n");
    return buffer_text(&out);
}

bool objection_package_run(const struct grading *grading, const char *tree, const struct objection_package *package)
{
    struct text empty;
    struct text real;
    return write_sources(grading, package, &empty, &real) &&
           write_package(grading, tree, "BUCK", run_buck(grading->arena, package));
}
