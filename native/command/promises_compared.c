#include "promises_compared.h"

#include "buffer.h"
#include "file_io.h"
#include "json.h"
#include "json_read.h"
#include "pyrepr.h"

#include <string.h>

struct compared_result {
    struct text old_path;
    struct text new_path;
    struct text old_sha256;
    struct text new_sha256;
    struct json_value *document;
    bool has_result;
};

struct compared_entry {
    struct text path;
    struct text old_sha256;
    struct text new_sha256;
    struct text old_text_sha256;
    struct text new_text_sha256;
    bool has_old_sha;
    bool has_new_sha;
    bool has_old_text;
    bool has_new_text;
    struct compared_result result;
};

struct compared_manifest {
    struct compared_entry *files;
    size_t count;
};

static bool refused(struct arena *arena, struct failure *failure, const char *what, struct text detail)
{
    struct buffer message;
    buffer_start(&message, arena);
    buffer_add_string(&message, "promises: refused compared file: ");
    buffer_add_string(&message, what);
    if (detail.length > 0) {
        buffer_add_string(&message, " ");
        pyrepr_text(&message, detail);
    }
    return failure_raise(failure, "InternalError", buffer_text(&message));
}

static bool valid_hex(char character)
{
    return (character >= '0' && character <= '9') || (character >= 'a' && character <= 'f');
}

static bool is_sha256(const struct json_value *value)
{
    if (value == NULL || value->kind != JSON_STRING || value->string.length != 64) {
        return false;
    }
    for (size_t i = 0; i < 64; i++) {
        if (!valid_hex(value->string.bytes[i])) {
            return false;
        }
    }
    return true;
}

static bool read_optional_sha(const struct json_value *object, const char *key, struct text *out, bool *present)
{
    const struct json_value *value = json_get_literal(object, key);
    *present = false;
    if (value == NULL || value->kind == JSON_NULL) {
        return true;
    }
    if (!is_sha256(value)) {
        return false;
    }
    *out = value->string;
    *present = true;
    return true;
}

static bool valid_verdict(struct text verdict)
{
    static const char *const words[] = {"kept", "new", "undecided", "removed", "weakened"};
    for (size_t i = 0; i < sizeof words / sizeof words[0]; i++) {
        if (text_is(verdict, words[i])) {
            return true;
        }
    }
    return false;
}

static bool stronger_valid(const struct json_value *item, const struct json_value *verdict)
{
    const struct json_value *stronger = json_get_literal(item, "stronger");
    if (stronger == NULL) {
        return !json_is_string(verdict, "kept");
    }
    return stronger->kind == JSON_TRUE || stronger->kind == JSON_FALSE || stronger->kind == JSON_NULL;
}

static bool result_item_ok(const struct json_value *item)
{
    if (item->kind != JSON_OBJECT) {
        return false;
    }
    const struct json_value *name = json_get_literal(item, "name");
    const struct json_value *verdict = json_get_literal(item, "verdict");
    if (name == NULL || name->kind != JSON_STRING || name->string.length == 0) {
        return false;
    }
    if (verdict == NULL || verdict->kind != JSON_STRING || !valid_verdict(verdict->string)) {
        return false;
    }
    return stronger_valid(item, verdict);
}

static bool compare_head_ok(const struct json_value *document)
{
    if (document == NULL || document->kind != JSON_OBJECT ||
        !json_is_string(json_get_literal(document, "schema"), "promise-compare/1")) {
        return false;
    }
    const struct json_value *verdict = json_get_literal(document, "verdict");
    return verdict != NULL && verdict->kind == JSON_STRING && valid_verdict(verdict->string);
}

static bool compare_document_ok(const struct json_value *document)
{
    if (!compare_head_ok(document)) {
        return false;
    }
    const struct json_value *promises = json_get_literal(document, "promises");
    if (promises == NULL || promises->kind != JSON_ARRAY) {
        return false;
    }
    for (size_t i = 0; i < promises->count; i++) {
        if (!result_item_ok(promises->items[i])) {
            return false;
        }
    }
    return true;
}

static bool read_result_text(const struct json_value *result, const char *key, struct text *out)
{
    const struct json_value *value = json_get_literal(result, key);
    if (value == NULL || value->kind != JSON_STRING || value->string.length == 0) {
        return false;
    }
    *out = value->string;
    return true;
}

static bool read_result_sha(const struct json_value *result, const char *key, struct text *out)
{
    const struct json_value *value = json_get_literal(result, key);
    if (!is_sha256(value)) {
        return false;
    }
    *out = value->string;
    return true;
}

static bool read_result_document(struct arena *arena, struct failure *failure, struct text bytes,
                                 struct json_value **document)
{
    struct failure local;
    failure_clear(&local);
    if (!json_parse(arena, bytes, document, &local)) {
        return refused(arena, failure, "result is not valid JSON", local.message);
    }
    if (!compare_document_ok(*document)) {
        return refused(arena, failure, "result is not a promise-compare/1 result", text_of(""));
    }
    return true;
}

static bool read_result_fields(const struct json_value *result, struct compared_result *out)
{
    return read_result_text(result, "old_path", &out->old_path) &&
           read_result_text(result, "new_path", &out->new_path) &&
           read_result_sha(result, "old_sha256", &out->old_sha256) &&
           read_result_sha(result, "new_sha256", &out->new_sha256);
}

static bool result_bytes_ok(const struct json_value *result)
{
    const struct json_value *bytes = json_get_literal(result, "bytes");
    return bytes != NULL && bytes->kind == JSON_STRING && bytes->string.length > 0;
}

static bool read_result(struct arena *arena, struct failure *failure, const struct json_value *entry,
                        struct compared_result *out)
{
    const struct json_value *result = json_get_literal(entry, "result");
    memset(out, 0, sizeof *out);
    if (result == NULL || result->kind == JSON_NULL) {
        return true;
    }
    if (result->kind != JSON_OBJECT) {
        return refused(arena, failure, "result is not an object", text_of(""));
    }
    if (!read_result_fields(result, out) || !result_bytes_ok(result)) {
        return refused(arena, failure, "result has missing or bad fields", text_of(""));
    }
    const struct json_value *bytes = json_get_literal(result, "bytes");
    if (!read_result_document(arena, failure, bytes->string, &out->document)) {
        return false;
    }
    out->has_result = true;
    return true;
}

static bool read_entry_shas(struct arena *arena, struct failure *failure, const struct json_value *entry,
                            struct compared_entry *out)
{
    if (!read_optional_sha(entry, "old_sha256", &out->old_sha256, &out->has_old_sha) ||
        !read_optional_sha(entry, "new_sha256", &out->new_sha256, &out->has_new_sha) ||
        !read_optional_sha(entry, "old_text_sha256", &out->old_text_sha256, &out->has_old_text) ||
        !read_optional_sha(entry, "new_text_sha256", &out->new_text_sha256, &out->has_new_text)) {
        return refused(arena, failure, "a digest is not a sha256", out->path);
    }
    return true;
}

static bool read_entry_path(struct arena *arena, struct failure *failure, const struct json_value *entry,
                            struct compared_entry *out)
{
    if (entry->kind != JSON_OBJECT) {
        return refused(arena, failure, "a file entry is not an object", text_of(""));
    }
    const struct json_value *path = json_get_literal(entry, "path");
    if (path == NULL || path->kind != JSON_STRING || path->string.length == 0) {
        return refused(arena, failure, "a file entry has no path", text_of(""));
    }
    out->path = path->string;
    return true;
}

static bool read_entry(struct arena *arena, struct failure *failure, const struct json_value *entry,
                       struct compared_entry *out)
{
    memset(out, 0, sizeof *out);
    return read_entry_path(arena, failure, entry, out) && read_entry_shas(arena, failure, entry, out) &&
           read_result(arena, failure, entry, &out->result);
}

static bool load_manifest(struct arena *arena, struct failure *failure, const struct json_value *document,
                          struct compared_manifest *manifest)
{
    memset(manifest, 0, sizeof *manifest);
    if (document->kind != JSON_OBJECT ||
        !json_number_equals(json_get_literal(document, "schema"), 1)) {
        return refused(arena, failure, "schema must be 1", text_of(""));
    }
    const struct json_value *files = json_get_literal(document, "files");
    if (files == NULL || files->kind != JSON_ARRAY) {
        return refused(arena, failure, "files must be an array", text_of(""));
    }
    manifest->files = arena_allocate(arena, (files->count + 1) * sizeof *manifest->files);
    for (size_t i = 0; i < files->count; i++) {
        if (!read_entry(arena, failure, files->items[i], &manifest->files[i])) {
            return false;
        }
        manifest->count++;
    }
    return true;
}

static const struct promise_binding_file *find_binding(const struct promise_report *report, struct text path)
{
    for (size_t i = 0; i < report->binding_count; i++) {
        const struct promise_binding_file *binding = &report->bindings[i];
        if (text_equal(binding->path, path) && binding->has_old && binding->has_new) {
            return binding;
        }
    }
    return NULL;
}

static bool result_binds(const struct promise_entry *entry, const struct compared_entry *item)
{
    if (!item->result.has_result) {
        return false;
    }
    return text_equal(item->result.old_path, entry->path) && text_equal(item->result.new_path, entry->path) &&
           text_equal(item->result.old_sha256, item->old_text_sha256) &&
           text_equal(item->result.new_sha256, item->new_text_sha256);
}

static bool entry_binds(const struct promise_entry *entry, const struct promise_binding_file *binding,
                        const struct compared_entry *item)
{
    if (!text_equal(item->path, entry->path) || !item->has_old_sha || !item->has_new_sha ||
        !item->has_old_text || !item->has_new_text) {
        return false;
    }
    if (!text_equal(item->old_sha256, binding->old_sha256) || !text_equal(item->new_sha256, binding->new_sha256)) {
        return false;
    }
    return result_binds(entry, item);
}

static const struct json_value *find_result_item(const struct json_value *document, struct text name)
{
    const struct json_value *promises = json_get_literal(document, "promises");
    const struct json_value *found = NULL;
    for (size_t i = 0; i < promises->count; i++) {
        const struct json_value *item = promises->items[i];
        const struct json_value *value = json_get_literal(item, "name");
        if (text_equal(value->string, name)) {
            if (found != NULL) {
                return NULL;
            }
            found = item;
        }
    }
    return found;
}

static const char *stronger_word(const struct json_value *stronger)
{
    if (stronger->kind == JSON_TRUE) {
        return "stronger";
    }
    if (stronger->kind == JSON_FALSE) {
        return "kept";
    }
    return "undecided";
}

static const char *result_word(const struct json_value *item)
{
    const struct json_value *verdict = json_get_literal(item, "verdict");
    if (json_is_string(verdict, "weakened")) {
        return "weaker";
    }
    if (json_is_string(verdict, "undecided")) {
        return "undecided";
    }
    if (!json_is_string(verdict, "kept")) {
        return NULL;
    }
    const struct json_value *stronger = json_get_literal(item, "stronger");
    return stronger == NULL ? NULL : stronger_word(stronger);
}

static void apply_entry(const struct promise_report *report, const struct compared_manifest *manifest,
                        struct promise_entry *entry)
{
    if (entry->kind != PROMISE_CHANGED && entry->kind != PROMISE_HELPER_CHANGED) {
        return;
    }
    entry->word = "changed";
    const struct promise_binding_file *binding = find_binding(report, entry->path);
    if (binding == NULL) {
        return;
    }
    for (size_t i = 0; i < manifest->count; i++) {
        const struct compared_entry *item = &manifest->files[i];
        if (!entry_binds(entry, binding, item)) {
            continue;
        }
        const struct json_value *result = find_result_item(item->result.document, entry->name);
        const char *word = result == NULL ? NULL : result_word(result);
        if (word != NULL) {
            entry->word = word;
        }
        return;
    }
}

bool promises_compared_apply(struct arena *arena, struct failure *failure, const char *path, struct promise_report *report)
{
    struct text bytes;
    struct json_value *document = NULL;
    struct compared_manifest manifest;
    if (!file_read(arena, path, &bytes, failure)) {
        return false;
    }
    struct failure local;
    failure_clear(&local);
    if (!json_parse(arena, bytes, &document, &local)) {
        return refused(arena, failure, "not valid JSON", local.message);
    }
    if (!load_manifest(arena, failure, document, &manifest)) {
        return false;
    }
    for (size_t i = 0; i < report->count; i++) {
        apply_entry(report, &manifest, &report->items[i]);
    }
    return true;
}
