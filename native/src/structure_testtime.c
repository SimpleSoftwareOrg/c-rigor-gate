#include "structure_model.h"

#include <stdlib.h>
#include <string.h>

struct testtime_spec {
    const char *name;
    size_t length;
    const char *rule;
};

struct testtime_row {
    const struct structure *module;
    struct text file;
    struct json_value *line;
    struct text function;
    const char *rule;
};

struct testtime_list {
    struct arena *arena;
    struct testtime_row *items;
    size_t count;
    size_t capacity;
};

struct testtime_scan {
    const struct structure_model *model;
    const struct structure *owner;
    const struct structure_unit *unit;
    struct testtime_list *rows;
};

static const struct testtime_spec testtime_specs[] = {
    {"__builtin_ia32_rdtsc", 20, "test-real-clock"},
    {"__builtin_ia32_rdtscp", 21, "test-real-clock"},
    {"__builtin_readcyclecounter", 26, "test-real-clock"},
    {"__rdtsc", 7, "test-real-clock"},
    {"__rdtscp", 8, "test-real-clock"},
    {"clock", 5, "test-real-clock"},
    {"clock_gettime", 13, "test-real-clock"},
    {"clock_nanosleep", 15, "test-sleep"},
    {"ftime", 5, "test-real-clock"},
    {"getrusage", 9, "test-real-clock"},
    {"gettimeofday", 12, "test-real-clock"},
    {"nanosleep", 9, "test-sleep"},
    {"sleep", 5, "test-sleep"},
    {"thrd_sleep", 10, "test-sleep"},
    {"time", 4, "test-real-clock"},
    {"times", 5, "test-real-clock"},
    {"timespec_get", 12, "test-real-clock"},
    {"usleep", 6, "test-sleep"},
};

static bool under_folder(struct text path, struct text folder)
{
    for (size_t place = 0; place + folder.length <= path.length; place++) {
        struct text rest = {path.bytes + place, path.length - place};
        bool boundary = place == 0 || path.bytes[place - 1] == '/';
        if (boundary && text_starts_with(rest, folder)) {
            return true;
        }
    }
    return false;
}

static bool has_named_stem(struct text base)
{
    struct text extension = text_after_last(base, '.');
    if (extension.length == base.length || extension.length == 0) {
        return false;
    }
    struct text stem = {base.bytes, base.length - extension.length - 1};
    return text_starts_with(stem, text_of("test_")) || text_ends_with(stem, text_of("_test")) ||
           text_ends_with(stem, text_of("-test")) || text_ends_with(stem, text_of(".test")) ||
           text_ends_with(stem, text_of(".spec"));
}

static bool is_named_test_file(struct text path)
{
    return under_folder(path, text_of("tests/")) || under_folder(path, text_of("test/")) ||
           under_folder(path, text_of("selftest/")) || has_named_stem(text_after_last(path, '/'));
}

static int compare_path_entry(const void *wanted, const void *entry)
{
    return text_compare(*(const struct text *)wanted, ((const struct structure_file_entry *)entry)->fact->path);
}

static bool is_product_file(const struct structure_model *model, struct text path)
{
    return bsearch(&path, model->files, model->file_count, sizeof *model->files, compare_path_entry) != NULL;
}

static bool unit_has_file(const struct structure_unit *unit, struct text path)
{
    for (size_t index = 0; index < unit->file_count; index++) {
        if (text_equal(unit->files[index].path, path)) {
            return true;
        }
    }
    return false;
}

static bool is_test_code_file(const struct structure_model *model, const struct structure *owner, struct text path)
{
    if (is_named_test_file(path)) {
        return true;
    }
    if (!structure_is_exempt(owner)) {
        return false;
    }
    return !is_product_file(model, path);
}

static const char *rule_for_name(struct text target)
{
    size_t low = 0;
    size_t high = sizeof testtime_specs / sizeof testtime_specs[0];
    if (target.length < 4 || target.length > 26) {
        return NULL;
    }
    while (low < high) {
        size_t middle = low + (high - low) / 2;
        struct text candidate = {testtime_specs[middle].name, testtime_specs[middle].length};
        int order = text_compare(target, candidate);
        if (order == 0) {
            return testtime_specs[middle].rule;
        }
        low = order > 0 ? middle + 1 : low;
        high = order > 0 ? high : middle;
    }
    return NULL;
}

static bool is_cpu_clock_name(struct text name)
{
    return text_is(name, "__rdtsc") || text_is(name, "_rdtsc") || text_is(name, "__rdtscp");
}

static const char *rule_for_target(const struct testtime_scan *scan, struct text target, struct text *reported)
{
    struct text prefix = text_of("static:");
    *reported = target;
    if (!text_starts_with(target, prefix)) {
        return rule_for_name(target);
    }
    struct text rest = {target.bytes + prefix.length, target.length - prefix.length};
    struct text name = text_after_last(rest, ':');
    if (name.length == rest.length || name.length == 0 || !is_cpu_clock_name(name)) {
        return NULL;
    }
    struct text file = {rest.bytes, rest.length - name.length - 1};
    if (file.length == 0 || is_product_file(scan->model, file) || unit_has_file(scan->unit, file)) {
        return NULL;
    }
    *reported = name;
    return "test-real-clock";
}

static void add_row(struct testtime_list *rows, struct testtime_row row)
{
    if (rows->count == rows->capacity) {
        size_t capacity = rows->capacity * 2 + 16;
        struct testtime_row *items = arena_allocate(rows->arena, capacity * sizeof *items);
        if (rows->count > 0) {
            memcpy(items, rows->items, rows->count * sizeof *items);
        }
        rows->items = items;
        rows->capacity = capacity;
    }
    rows->items[rows->count++] = row;
}

static void scan_sites(const struct testtime_scan *scan, const struct structure_sites *sites)
{
    for (size_t index = 0; index < sites->count; index++) {
        const struct structure_site *site = &sites->items[index];
        struct text reported = site->target;
        const char *rule = rule_for_target(scan, site->target, &reported);
        if (rule != NULL && is_test_code_file(scan->model, scan->owner, site->file)) {
            struct testtime_row row = {scan->owner, site->file, site->line, reported, rule};
            add_row(scan->rows, row);
        }
    }
}

static void scan_function(const struct testtime_scan *scan, const struct structure_function *func)
{
    if (is_test_code_file(scan->model, scan->owner, func->file)) {
        for (size_t index = 0; index < func->call_count; index++) {
            const struct structure_call *call = &func->calls[index];
            struct text reported = call->target;
            const char *rule = rule_for_target(scan, call->target, &reported);
            if (rule != NULL) {
                struct testtime_row row = {scan->owner, func->file, call->line, reported, rule};
                add_row(scan->rows, row);
            }
        }
    }
    scan_sites(scan, &func->refs);
}

static void scan_unit(const struct testtime_scan *scan)
{
    for (size_t index = 0; index < scan->unit->function_count; index++) {
        scan_function(scan, &scan->unit->functions[index]);
    }
    scan_sites(scan, &scan->unit->refs);
}

static int compare_rows(const void *left, const void *right)
{
    const struct testtime_row *first = left;
    const struct testtime_row *second = right;
    int order = text_compare(first->file, second->file);
    order = order != 0 ? order : structure_line_compare(first->line, second->line);
    order = order != 0 ? order : text_compare(first->function, second->function);
    order = order != 0 ? order : strcmp(first->rule, second->rule);
    return order != 0 ? order : text_compare(first->module->label, second->module->label);
}

static bool same_finding(const struct testtime_row *first, const struct testtime_row *second)
{
    return text_equal(first->file, second->file) && structure_line_compare(first->line, second->line) == 0 &&
           text_equal(first->function, second->function) && strcmp(first->rule, second->rule) == 0;
}

static void emit_finding(struct structure_model *model, const struct testtime_row *row)
{
    struct json_value *finding = structure_finding(model, row->rule, SEVERITY_ERROR);
    structure_put(model, finding, "module", row->module->label);
    structure_put(model, finding, "file", row->file);
    structure_put_value(model, finding, "line", row->line);
    structure_put(model, finding, "function", row->function);
}

void structure_testtime_findings(struct structure_model *model, const struct structure_set *set)
{
    struct testtime_list rows = {model->arena, NULL, 0, 0};
    for (size_t module = 0; module < set->count; module++) {
        const struct structure *owner = &set->items[module];
        for (size_t unit = 0; unit < owner->unit_count; unit++) {
            struct testtime_scan scan = {model, owner, &owner->units[unit], &rows};
            scan_unit(&scan);
        }
    }
    if (rows.count == 0) {
        return;
    }
    qsort(rows.items, rows.count, sizeof *rows.items, compare_rows);
    for (size_t index = 0; index < rows.count; index++) {
        if (index == 0 || !same_finding(&rows.items[index - 1], &rows.items[index])) {
            emit_finding(model, &rows.items[index]);
        }
    }
}
