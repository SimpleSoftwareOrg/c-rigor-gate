#include "catalog_judge.h"

#include "buffer.h"
#include "catalog_run.h"
#include "directory.h"

static bool is_name_of_list(const struct catalog_list *list, struct text name)
{
    for (size_t i = 0; i < list->count; i++) {
        if (text_equal(list->items[i].name, name)) {
            return true;
        }
    }
    return false;
}

bool catalog_removed(struct catalog_run *run)
{
    struct arena *arena = run->context->arena;
    for (size_t i = 0; i < run->base_locks->count; i++) {
        const struct json_value *lock = run->base_locks->items[i];
        struct text name = json_get_literal(lock, "name")->string;
        if (is_name_of_list(&run->list, name)) {
            continue;
        }
        bool approved = approvals_covering(&run->approvals, "catalog-removal", name) != NULL;
        struct json_value *finding = catalog_judge_finding(run, "catalog-removed", approved ? SEVERITY_INFO : SEVERITY_ERROR, name);
        json_put_literal(arena, finding, "lock", json_string(arena, json_get_literal(lock, "path")->string));
    }
    return true;
}

static bool judge_item(struct catalog_run *run, const struct catalog_item *item)
{
    struct catalog_sides sides;
    bool trusted = false;
    if (!catalog_built(run, item)) {
        return true;
    }
    if (!catalog_read_scan(run, item, &sides) || !catalog_read_locks(run, &sides)) {
        return false;
    }
    catalog_scan_findings(run, &sides);
    return catalog_confirmed(run, &sides, &trusted) && catalog_compare(run, &sides, trusted);
}

static bool is_base_lock(const struct json_value *lock)
{
    static const char *const keys[] = {"name", "path", "text"};
    bool shaped = lock->kind == JSON_OBJECT && lock->count == sizeof keys / sizeof keys[0];
    for (size_t i = 0; shaped && i < sizeof keys / sizeof keys[0]; i++) {
        const struct json_value *value = json_get_literal(lock, keys[i]);
        shaped = value != NULL && value->kind == JSON_STRING;
    }
    return shaped;
}

static bool load_approvals(struct judge_context *context, struct catalog_run *run)
{
    const struct json_value *given = json_get_literal(context->manifest->inputs, "approvals");
    const char *path = NULL;
    if (given == NULL || given->kind == JSON_NULL) {
        return true;
    }
    return judge_path(context, "approvals", &path) && approvals_load_resolved(context, path, &run->approvals);
}

static bool load_base(struct judge_context *context, struct catalog_run *run)
{
    const char *locks_path = NULL;
    struct json_value *locks = NULL;
    if (!judge_path(context, "base_locks", &locks_path) || !judge_read_json(context, locks_path, &locks)) {
        return false;
    }
    run->base_locks = json_get_literal(locks, "locks");
    bool shaped = json_number_equals(json_get_literal(locks, "schema"), 2) && run->base_locks != NULL && run->base_locks->kind == JSON_ARRAY;
    for (size_t i = 0; shaped && i < run->base_locks->count; i++) {
        shaped = is_base_lock(run->base_locks->items[i]);
    }
    return (shaped || judge_internal_error(context, text_of("catalog: base_locks is not {schema 2, locks: [{name, path, text}]}"))) &&
           load_approvals(context, run) && catalog_plan_load(context, run);
}

static bool load_structures(struct judge_context *context, struct catalog_run *run)
{
    const struct json_value *given = json_get_literal(context->manifest->inputs, "structure");
    const char *path = NULL;
    struct directory_listing listing;
    bool listed = run->list.count > 0;
    if (given == NULL || given->kind == JSON_NULL) {
        return !listed || judge_internal_error(context, text_of("catalog: structure is null, but catalogs.toml lists a catalog"));
    }
    if (!judge_path(context, "structure", &path)) {
        return false;
    }
    if (!directory_exists(path)) {
        return judge_internal_error(context, text_of("catalog: structure names no directory"));
    }
    if (!directory_list(context->arena, path, &listing, context->failure)) {
        return false;
    }
    if (listing.count == 0) {
        return !listed || judge_internal_error(context, text_of("catalog: structure is empty, but catalogs.toml lists a catalog"));
    }
    return structure_load_directory(context->arena, path, &run->structures, context->failure);
}

static bool load_run(struct judge_context *context, struct catalog_run *run)
{
    const char *list_path = NULL;
    const char *facts_path = NULL;
    *run = (struct catalog_run){.context = context};
    if (!judge_path(context, "catalogs", &list_path) || !catalog_list_read(context, list_path, &run->list) ||
        !judge_path(context, "scans", &run->scans) || !judge_path(context, "tree", &run->tree) ||
        !judge_path(context, "gitfacts", &facts_path) || !gitfacts_load(context->arena, facts_path, &run->facts, context->failure)) {
        return false;
    }
    if (!load_structures(context, run)) {
        return false;
    }
    run->test_only = catalog_test_only(context->arena, &run->structures);
    return load_base(context, run);
}

static struct text parent_dir(struct text path)
{
    size_t slash = path.length;
    while (slash > 0 && path.bytes[slash - 1] != '/') {
        slash--;
    }
    return slash == 0 ? text_of("") : (struct text){path.bytes, slash - 1};
}

static size_t split_parts(struct text dir, struct text parts[5])
{
    size_t count = 0;
    size_t start = 0;
    for (size_t index = 0; dir.length > 0 && index <= dir.length && count < 5; index++) {
        if (index == dir.length || dir.bytes[index] == '/') {
            parts[count++] = (struct text){dir.bytes + start, index - start};
            start = index + 1;
        }
    }
    return count;
}

static struct text find_pair(const struct catalog_pair *pairs, size_t count, struct text key)
{
    for (size_t index = 0; index < count; index++) {
        if (text_equal(pairs[index].key, key)) {
            return pairs[index].value;
        }
    }
    return text_of("");
}

static void emit_name_finding(struct catalog_run *run, const struct catalog_item *item, const char *rule, struct text expected)
{
    struct arena *arena = run->context->arena;
    struct json_value *finding = catalog_judge_finding(run, rule, SEVERITY_ERROR, item->name);
    json_put_literal(arena, finding, "source", json_string(arena, item->source));
    if (expected.length > 0) {
        json_put_literal(arena, finding, "expected", json_string(arena, expected));
    }
}

static struct text join_texts(struct arena *arena, struct text first, const char *sep, struct text second)
{
    struct buffer out;
    buffer_start(&out, arena);
    buffer_add_text(&out, first);
    buffer_add_string(&out, sep);
    buffer_add_text(&out, second);
    return buffer_text(&out);
}

static void check_system_path(struct catalog_run *run, const struct catalog_item *item, const struct text parts[5], size_t count)
{
    struct text root = join_texts(run->context->arena, text_of("systems"), "/", parts[1]);
    struct text system = find_pair(run->list.systems.items, run->list.systems.count, root);
    if (system.length == 0) {
        emit_name_finding(run, item, "catalog-outside-system", text_of(""));
        return;
    }
    struct text wanted = join_texts(run->context->arena, system, ".", count == 4 ? parts[2] : text_of("foreign"));
    if (!text_equal(item->name, wanted)) {
        emit_name_finding(run, item, "catalog-name-path", wanted);
    }
}

static bool is_system_dir(const struct text parts[5], size_t count)
{
    bool cat = count == 4 && text_is(parts[0], "systems") && text_is(parts[3], "catalog");
    return cat || (count == 3 && text_is(parts[0], "systems") && text_is(parts[2], "foreign"));
}

static bool is_lib_mod_dir(const struct text parts[5], size_t count)
{
    return count == 4 && text_is(parts[0], "lib") && text_is(parts[1], "mod") && text_is(parts[3], "catalog");
}

static void check_one_name(struct catalog_run *run, const struct catalog_item *item)
{
    struct text dir = parent_dir(item->source);
    struct text parts[5];
    size_t count = split_parts(dir, parts);
    if (run->list.has_systems && is_system_dir(parts, count)) {
        check_system_path(run, item, parts, count);
    } else if (is_lib_mod_dir(parts, count) && !text_equal(item->name, parts[2])) {
        emit_name_finding(run, item, "catalog-name-path", parts[2]);
    }
    struct text reserved = find_pair(run->list.reserved.items, run->list.reserved.count, item->name);
    if (reserved.length > 0 && !text_equal(dir, reserved)) {
        emit_name_finding(run, item, "catalog-name-reserved", reserved);
    }
}

void catalog_check_names(struct catalog_run *run)
{
    for (size_t index = 0; index < run->list.count; index++) {
        check_one_name(run, &run->list.items[index]);
    }
}

bool catalog_judge(struct judge_context *context)
{
    const struct json_value *catalogs = json_get_literal(context->manifest->inputs, "catalogs");
    struct catalog_run run;
    if (catalogs == NULL || catalogs->kind != JSON_STRING) {
        judge_finding(context, "not-applicable", SEVERITY_INFO);
        return true;
    }
    if (!load_run(context, &run)) {
        return false;
    }
    catalog_check_names(&run);
    for (size_t i = 0; i < run.list.count; i++) {
        if (!judge_item(&run, &run.list.items[i])) {
            return false;
        }
    }
    json_put_literal(context->arena, context->result->metadata, "catalogs", json_integer(context->arena, (long long)run.list.count));
    return catalog_unlisted(&run) && catalog_casts(&run) && catalog_removed(&run);
}
