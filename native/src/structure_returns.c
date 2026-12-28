#include "structure_decide.h"
#include "structure_results.h"

static const struct structure_facts *return_conventions(const struct structure_unit *unit)
{
    return &unit->return_conventions;
}

static const char *reason_of(struct text kind)
{
    static const char *const reasons[][2] = {{"integer", "plain-signed-integer"},
                                             {"bool", "bool-without-predicate-name"},
                                             {"negative", "returns-negative"},
                                             {"null", "returns-null"},
                                             {"member", "status-not-first"}};
    for (size_t i = 0; i < sizeof reasons / sizeof reasons[0]; i++) {
        if (text_is(kind, reasons[i][0])) {
            return reasons[i][1];
        }
    }
    return "";
}

static void emit(struct structure_model *model, const struct result_row *row)
{
    struct json_value *finding = structure_finding(model, "return-convention", SEVERITY_ERROR);
    structure_put(model, finding, "module", model->graded[row->module]->label);
    structure_put(model, finding, "file", row->fact->file);
    structure_put_value(model, finding, "line", row->fact->line);
    structure_put(model, finding, "name", row->fact->name);
    structure_put(model, finding, "type", row->fact->target);
    structure_put(model, finding, "why", text_of(reason_of(row->fact->kind)));
}

static void note_unjudged(struct structure_model *model, const struct result_rows *rows)
{
    long long functions = 0;
    for (size_t i = 0; i < rows->count; i++) {
        functions += text_is(rows->items[i].fact->kind, "member") ? 0 : 1;
    }
    if (functions > 0) {
        struct json_value *finding = structure_finding(model, "no-status-type", SEVERITY_INFO);
        structure_put_value(model, finding, "functions", json_integer(model->arena, functions));
    }
}

void structure_return_findings(struct structure_model *model, const struct structure_policy *policy)
{
    struct result_rows rows = structure_owned_results(model, return_conventions);
    if (policy->status_type.length == 0) {
        note_unjudged(model, &rows);
        return;
    }
    for (size_t i = 0; i < rows.count; i++) {
        const struct structure_fact *fact = rows.items[i].fact;
        if (!text_is(fact->kind, "member") || text_equal(fact->target, policy->status_type)) {
            emit(model, &rows.items[i]);
        }
    }
}
