#include "promise_buck.h"

#include "buckfiles.h"
#include "buffer.h"
#include "layout_text.h"
#include "promise_path.h"
#include "pyast.h"
#include "repo_path.h"

#include <limits.h>
#include <string.h>

struct buck_parse {
    const struct grading *grading;
    struct text path;
    struct buffer *targets;
};

struct promise_call {
    struct buck_parse *parse;
    const struct py_node *call;
    struct text name;
    struct text package;
    bool prove;
    bool has_unwind;
    long long unwind;
};

static bool buck_refuse(const struct buck_parse *parse, const char *what)
{
    struct buffer message;
    buffer_start(&message, parse->grading->arena);
    buffer_add_string(&message, "promise BUCK ");
    buffer_add_text(&message, repo_path_display(parse->grading->arena, parse->path));
    buffer_add_string(&message, ": ");
    buffer_add_string(&message, what);
    return failure_raise(parse->grading->failure, "InternalError", buffer_text(&message));
}

static bool is_package_buck(struct text path)
{
    if (!text_is(text_after_last(path, '/'), "BUCK")) {
        return false;
    }
    struct text directory = layout_dirname(path);
    return text_is(directory, "promises") || text_ends_with(directory, text_of("/promises"));
}

static const struct py_node *keyword_value(const struct py_node *call, const char *name)
{
    for (size_t i = buck_keyword_count(call); i > 0; i--) {
        const struct py_node *keyword = buck_keyword_at(call, i - 1);
        if (keyword->has_text && text_is(keyword->text, name)) {
            return keyword->items[0];
        }
    }
    return NULL;
}

static bool keyword_known(struct text name)
{
    static const char *const names[] = {"name", "srcs", "headers", "deps", "visibility", "prove", "unwind"};
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) {
        if (text_is(name, names[i])) {
            return true;
        }
    }
    return false;
}

static bool keyword_names_ok(const struct buck_parse *parse, const struct py_node *call)
{
    for (size_t i = 0; i < buck_keyword_count(call); i++) {
        const struct py_node *keyword = buck_keyword_at(call, i);
        if (!keyword->has_text || !keyword_known(keyword->text)) {
            return buck_refuse(parse, "a keyword that is not a literal c_promise keyword");
        }
    }
    return true;
}

static bool keyword_lists_ok(const struct buck_parse *parse, const struct py_node *call)
{
    for (size_t i = 0; i < buck_keyword_count(call); i++) {
        const struct py_node *keyword = buck_keyword_at(call, i);
        bool listed = text_is(keyword->text, "srcs") || text_is(keyword->text, "headers") ||
                      text_is(keyword->text, "deps") || text_is(keyword->text, "visibility");
        if (listed && !buck_is_string_list(keyword->items[0])) {
            return buck_refuse(parse, "a c_promise list is not a literal list of strings");
        }
    }
    return true;
}

static bool read_text_node(const struct buck_parse *parse, const struct py_node *node, const char *what,
                           struct text *out)
{
    if (node == NULL || !buck_is_string(node)) {
        return buck_refuse(parse, what);
    }
    *out = (struct text){arena_copy(parse->grading->arena, node->text.bytes, node->text.length), node->text.length};
    return true;
}

static bool read_bool_node(const struct buck_parse *parse, const struct py_node *node, bool *out)
{
    if (node == NULL || node->kind != PY_CONSTANT) {
        return buck_refuse(parse, "prove is not a literal bool");
    }
    if (node->detail == (int)PY_CONSTANT_TRUE) {
        *out = true;
        return true;
    }
    if (node->detail == (int)PY_CONSTANT_FALSE) {
        *out = false;
        return true;
    }
    return buck_refuse(parse, "prove is not a literal bool");
}

static bool read_decimal(struct text word, long long *out)
{
    if (word.length == 0) {
        return false;
    }
    long long value = 0;
    for (size_t i = 0; i < word.length; i++) {
        if (word.bytes[i] < '0' || word.bytes[i] > '9') {
            return false;
        }
        int digit = word.bytes[i] - '0';
        if (value > (LLONG_MAX - digit) / 10) {
            return false;
        }
        value = value * 10 + digit;
    }
    *out = value;
    return true;
}

static bool read_unwind_node(const struct buck_parse *parse, const struct py_node *node, long long *out)
{
    bool integer = node != NULL && node->kind == PY_CONSTANT && node->detail == (int)PY_CONSTANT_INT && node->has_text;
    if (!integer || !read_decimal(node->text, out) || *out <= 0) {
        return buck_refuse(parse, "unwind is not a positive integer literal");
    }
    return true;
}

static bool add_source(struct promise_call *call, const struct py_node *source, struct text label)
{
    struct buck_parse *parse = call->parse;
    if (!buck_is_string(source) || repo_path_unsafe_reason(source->text) != NULL || source->text.length == 0) {
        return buck_refuse(parse, "a source is not a literal relative path");
    }
    struct text path = layout_join(parse->grading->arena, call->package, source->text);
    struct text prefix;
    if (!promise_path(path, &prefix)) {
        return buck_refuse(parse, "a promise source is outside a promises package");
    }
    struct promise_target target = {path, label, call->prove, call->unwind, NULL, 0};
    buffer_add(parse->targets, (const char *)&target, sizeof target);
    return true;
}

static bool read_sources(struct promise_call *call, const struct py_node *sources, struct text label)
{
    if (sources == NULL) {
        return call->prove ? buck_refuse(call->parse, "prove without a source") : true;
    }
    if (!buck_is_string_list(sources)) {
        return buck_refuse(call->parse, "srcs is not a literal list of strings");
    }
    if (call->prove && sources->count != 1) {
        return buck_refuse(call->parse, "prove without exactly one source");
    }
    for (size_t i = 0; i < sources->count; i++) {
        if (!add_source(call, sources->items[i], label)) {
            return false;
        }
    }
    return true;
}

static bool call_bounds(struct promise_call *call)
{
    const struct py_node *call_node = call->call;
    struct buck_parse *parse = call->parse;
    const struct py_node *prove = keyword_value(call_node, "prove");
    if (prove != NULL && !read_bool_node(parse, prove, &call->prove)) {
        return false;
    }
    const struct py_node *unwind = keyword_value(call_node, "unwind");
    call->has_unwind = unwind != NULL;
    if (unwind != NULL && !read_unwind_node(parse, unwind, &call->unwind)) {
        return false;
    }
    if (call->prove && !call->has_unwind) {
        return buck_refuse(parse, "prove without unwind");
    }
    return !(!call->prove && call->has_unwind) || buck_refuse(parse, "unwind without prove");
}

static bool call_values(struct promise_call *call)
{
    const struct py_node *call_node = call->call;
    struct buck_parse *parse = call->parse;
    if (buck_positional(call_node) != 0 || !keyword_names_ok(parse, call_node) || !keyword_lists_ok(parse, call_node)) {
        return buck_refuse(parse, "a c_promise call takes keyword arguments only");
    }
    return read_text_node(parse, keyword_value(call_node, "name"), "name is not a string literal", &call->name) &&
           call_bounds(call);
}

static struct text target_label(struct arena *arena, struct text package, struct text name)
{
    struct buffer label;
    buffer_start(&label, arena);
    buffer_add_string(&label, "//");
    buffer_add_text(&label, package);
    buffer_add_byte(&label, ':');
    buffer_add_text(&label, name);
    return buffer_text(&label);
}

static bool read_call(struct buck_parse *parse, const struct py_node *call_node)
{
    if (buck_positional(call_node) != 0) {
        return buck_refuse(parse, "a c_promise call takes keyword arguments only");
    }
    struct promise_call call = {parse, call_node, {NULL, 0}, layout_dirname(parse->path), false, false, 0};
    if (!keyword_names_ok(parse, call_node) || !call_values(&call)) {
        return false;
    }
    struct text label = target_label(parse->grading->arena, call.package, call.name);
    return read_sources(&call, keyword_value(call_node, "srcs"), label);
}

static bool scan_statement(struct buck_parse *parse, const struct py_node *statement)
{
    if (statement->kind != PY_EXPR || statement->count == 0) {
        return true;
    }
    const struct py_node *call = statement->items[0];
    if (call->kind != PY_CALL || call->count == 0 || call->items[0]->kind != PY_NAME ||
        !text_is(call->items[0]->text, "c_promise")) {
        return true;
    }
    return read_call(parse, call);
}

static bool parse_buck_bytes(struct buck_parse *parse, struct text bytes)
{
    struct arena scratch;
    struct py_node *module = NULL;
    size_t deep_line = 0;
    arena_open(&scratch);
    enum py_parse_result parsed = py_parse(&scratch, bytes, &module, &deep_line);
    bool good = parsed == PY_PARSE_OK;
    if (good) {
        for (size_t i = 0; i < module->count; i++) {
            if (!scan_statement(parse, module->items[i])) {
                good = false;
                break;
            }
        }
    }
    arena_close(&scratch);
    return good || buck_refuse(parse, "not a build file that the reader takes literally");
}

struct buck_list {
    const struct grading *grading;
    struct text *paths;
    struct text *blobs;
    struct text *contents;
    size_t count;
    struct buffer *targets;
};

static size_t select_bucks(const struct git_entries *entries, struct text *paths, struct text *blobs)
{
    size_t count = 0;
    for (size_t i = 0; i < entries->count; i++) {
        const struct git_entry *entry = &entries->items[i];
        bool plain = text_is(entry->mode, "100644") || text_is(entry->mode, "100755");
        if (plain && text_is(entry->kind, "blob") && is_package_buck(entry->path)) {
            paths[count] = entry->path;
            blobs[count] = entry->blob;
            count++;
        }
    }
    return count;
}

static bool parse_buck_list(const struct buck_list *list)
{
    for (size_t i = 0; i < list->count; i++) {
        struct buck_parse parse = {list->grading, list->paths[i], list->targets};
        if (!parse_buck_bytes(&parse, list->contents[i])) {
            return false;
        }
    }
    return true;
}

static bool build_target_list(const struct promise_base_scan *scan, struct buck_list *list)
{
    struct arena *arena = scan->grading->arena;
    size_t capacity = scan->entries->count + 1;
    *list = (struct buck_list){scan->grading, arena_allocate(arena, capacity * sizeof(struct text)),
                               arena_allocate(arena, capacity * sizeof(struct text)),
                               arena_allocate(arena, capacity * sizeof(struct text)), 0, list->targets};
    list->count = select_bucks(scan->entries, list->paths, list->blobs);
    if (list->count == 0) {
        return true;
    }
    return git_read_blobs(scan->git, list->blobs, list->count, list->contents) && parse_buck_list(list);
}

bool promise_targets_read_base(const struct promise_base_scan *scan)
{
    struct buffer targets;
    buffer_start(&targets, scan->grading->arena);
    struct buck_list list = {.targets = &targets};
    scan->out->items = NULL;
    scan->out->count = 0;
    if (!build_target_list(scan, &list)) {
        return false;
    }
    scan->out->items = (struct promise_target *)(void *)targets.bytes;
    scan->out->count = targets.length / sizeof(struct promise_target);
    return true;
}
