#include "structure_decide.h"
#include "structure_results.h"

static const struct structure_facts *page_totals(const struct structure_unit *unit)
{
    return &unit->page_totals;
}

static void emit(struct structure_model *model, const struct result_row *row)
{
    const char *rule = text_is(row->fact->kind, "stated") ? "page-rest-stated" : "page-total-unread";
    struct json_value *finding = structure_finding(model, rule, SEVERITY_INFO);
    structure_put(model, finding, "module", model->graded[row->module]->label);
    structure_put(model, finding, "file", row->fact->file);
    structure_put_value(model, finding, "line", row->fact->line);
    structure_put(model, finding, "name", row->fact->name);
}

void structure_page_findings(struct structure_model *model)
{
    struct result_rows rows = structure_owned_results(model, page_totals);
    for (size_t i = 0; i < rows.count; i++) {
        emit(model, &rows.items[i]);
    }
}
