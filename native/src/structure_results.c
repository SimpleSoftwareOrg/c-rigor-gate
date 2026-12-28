#include "structure_decide.h"
#include "structure_results.h"

#include <stdlib.h>

static struct text package_of(struct text label)
{
    size_t start = 0;
    size_t end = label.length;
    while (start < label.length && label.bytes[start] == '/') {
        start++;
    }
    while (end > start && label.bytes[end - 1] != ':') {
        end--;
    }
    return (struct text){label.bytes + start, end > start ? end - start - 1 : 0};
}

static bool in_package(struct text label, struct text file)
{
    struct text package = package_of(label);
    return package.length > 0 && file.length > package.length && file.bytes[package.length] == '/' && text_starts_with(file, package);
}

static int compare_facts(const struct structure_fact *first, const struct structure_fact *second)
{
    int order = text_compare(first->file, second->file);
    order = order != 0 ? order : structure_line_compare(first->line, second->line);
    order = order != 0 ? order : text_compare(first->name, second->name);
    order = order != 0 ? order : text_compare(first->kind, second->kind);
    return order != 0 ? order : text_compare(first->target, second->target);
}

static int compare_owned(const void *left, const void *right)
{
    const struct result_row *first = left;
    const struct result_row *second = right;
    int order = compare_facts(first->fact, second->fact);
    order = order != 0 ? order : (first->rank > second->rank) - (first->rank < second->rank);
    return order != 0 ? order : (first->module > second->module) - (first->module < second->module);
}

static int compare_discarded(const void *left, const void *right)
{
    const struct result_row *first = left;
    const struct result_row *second = right;
    int order = (first->module > second->module) - (first->module < second->module);
    return order != 0 ? order : compare_facts(first->fact, second->fact);
}

static const struct structure_facts *unmarked_results(const struct structure_unit *unit)
{
    return &unit->unmarked_results;
}

static const struct structure_facts *discarded_results(const struct structure_unit *unit)
{
    return &unit->discarded_results;
}

static struct result_rows collect(const struct structure_model *model, result_facts_getter facts_of)
{
    struct result_rows rows = {NULL, 0};
    size_t total = 0;
    for (size_t i = 0; i < model->unit_count; i++) {
        total += facts_of(model->units[i].unit)->count;
    }
    rows.items = arena_allocate(model->arena, (total + 1) * sizeof *rows.items);
    for (size_t i = 0; i < model->unit_count; i++) {
        const struct structure_facts *facts = facts_of(model->units[i].unit);
        size_t module = model->units[i].module;
        for (size_t j = 0; j < facts->count; j++) {
            size_t rank = in_package(model->graded[module]->label, facts->items[j].file) ? 0 : 1;
            rows.items[rows.count++] = (struct result_row){module, &facts->items[j], rank};
        }
    }
    return rows;
}

static void emit(struct structure_model *model, const char *rule, const struct result_row *row)
{
    struct json_value *finding = structure_finding(model, rule, SEVERITY_ERROR);
    structure_put(model, finding, "module", model->graded[row->module]->label);
    structure_put(model, finding, "file", row->fact->file);
    structure_put_value(model, finding, "line", row->fact->line);
    structure_put(model, finding, "name", row->fact->name);
}

struct result_rows structure_owned_results(const struct structure_model *model, result_facts_getter facts_of)
{
    struct result_rows rows = collect(model, facts_of);
    size_t kept = 0;
    qsort(rows.items, rows.count, sizeof *rows.items, compare_owned);
    for (size_t i = 0; i < rows.count; i++) {
        if (kept == 0 || compare_facts(rows.items[kept - 1].fact, rows.items[i].fact) != 0) {
            rows.items[kept++] = rows.items[i];
        }
    }
    rows.count = kept;
    return rows;
}

static void unmarked_findings(struct structure_model *model)
{
    struct result_rows rows = structure_owned_results(model, unmarked_results);
    for (size_t i = 0; i < rows.count; i++) {
        emit(model, "missing-warn-unused-result", &rows.items[i]);
    }
}

static bool is_discardable(const struct json_value *listed, struct text name)
{
    for (size_t i = 0; listed != NULL && i < listed->count; i++) {
        if (text_equal(listed->items[i]->string, name)) {
            return true;
        }
    }
    return false;
}

static void discarded_findings(struct structure_model *model, const struct json_value *discardable)
{
    struct result_rows rows = collect(model, discarded_results);
    qsort(rows.items, rows.count, sizeof *rows.items, compare_discarded);
    for (size_t i = 0; i < rows.count; i++) {
        const struct result_row *row = &rows.items[i];
        struct text label = model->graded[row->module]->label;
        bool repeated = i > 0 && compare_discarded(&rows.items[i - 1], row) == 0;
        if (!repeated && !is_discardable(discardable == NULL ? NULL : json_get(discardable, label), row->fact->name)) {
            emit(model, "discarded-result", row);
        }
    }
}

void structure_result_findings(struct structure_model *model, const struct structure_policy *policy)
{
    unmarked_findings(model);
    discarded_findings(model, policy->discardable);
}
