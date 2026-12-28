#include "verdict_assumptions.h"

#include "baselines.h"
#include "buffer.h"
#include "pycheck.h"
#include "pyvalue.h"
#include "text_set.h"
#include "verdict_inputs.h"

#include <stdlib.h>
#include <string.h>

struct assumption {
    struct text kind;
    struct text name;
    struct text reason;
};

struct assumption_list {
    struct arena *arena;
    struct assumption *items;
    size_t count;
};

struct used_stems {
    struct text_set names;
    struct json_value *others;
};

struct stem_collector {
    struct arena *arena;
    struct text *names;
    size_t count;
    struct json_value *others;
};

struct baseline_check {
    struct arena *arena;
    const struct json_value *gates;
    long long *totals;
    struct json_value *problems;
};

static const struct json_value *approvals_used_in(const struct json_value *document)
{
    return json_get_literal(json_get_literal(document, "metadata"), "approvals_used");
}

static size_t used_capacity(const struct gate_documents *documents)
{
    size_t total = 0;
    for (size_t i = 0; i < documents->order->count; i++) {
        const struct json_value *used = approvals_used_in(documents->items[i]);
        total += used != NULL && used->kind == JSON_ARRAY ? used->count : 0;
    }
    return total;
}

static void take_stems(struct stem_collector *collector, const struct json_value *listed)
{
    for (size_t i = 0; listed != NULL && listed->kind == JSON_ARRAY && i < listed->count; i++) {
        struct json_value *stem = listed->items[i];
        if (stem->kind == JSON_STRING) {
            collector->names[collector->count++] = stem->string;
        } else {
            json_append(collector->arena, collector->others, stem);
        }
    }
}

static void collect_used_stems(struct arena *arena, const struct gate_documents *documents, struct used_stems *used)
{
    struct stem_collector collector = {arena, arena_allocate(arena, (used_capacity(documents) + 1) * sizeof *collector.names), 0,
                                       json_new(arena, JSON_ARRAY)};
    for (size_t i = 0; i < documents->order->count; i++) {
        take_stems(&collector, approvals_used_in(documents->items[i]));
    }
    text_set_build(arena, collector.names, collector.count, &used->names);
    used->others = collector.others;
}

static bool stem_is_used(const struct used_stems *used, const struct json_value *stem)
{
    if (stem->kind == JSON_STRING) {
        return text_set_has(&used->names, stem->string);
    }
    for (size_t i = 0; i < used->others->count; i++) {
        if (pyvalue_equal(used->others->items[i], stem)) {
            return true;
        }
    }
    return false;
}

static struct text baseline_name(struct arena *arena, struct text gate, const struct json_value *finding)
{
    const struct json_value *violation = json_get_literal(finding, "violation");
    bool has_violation = violation != NULL && violation->kind == JSON_STRING && violation->string.length > 0;
    struct text rule = has_violation ? violation->string : text_of(baselines_rule);
    struct buffer buffer;
    buffer_start(&buffer, arena);
    buffer_add_text(&buffer, gate);
    buffer_add_byte(&buffer, ':');
    buffer_add_text(&buffer, rule);
    return buffer_text(&buffer);
}

static void add_baseline_entries(struct assumption_list *list, struct text gate, const struct json_value *document)
{
    const struct json_value *findings = document == NULL ? NULL : json_get_literal(document, "findings");
    for (size_t i = 0; findings != NULL && findings->kind == JSON_ARRAY && i < findings->count; i++) {
        const struct json_value *finding = findings->items[i];
        bool baselined = json_is_string(json_get_literal(finding, "rule"), baselines_rule) &&
                         json_is_string(json_get_literal(finding, "severity"), "info");
        if (baselined) {
            list->items[list->count++] = (struct assumption){text_of("baseline"), baseline_name(list->arena, gate, finding), text_of("")};
        }
    }
}

static void add_approval_entries(struct assumption_list *list, const struct gate_documents *documents, const struct approval_set *approvals)
{
    if (approvals == NULL || approvals->count == 0) {
        return;
    }
    struct used_stems used;
    collect_used_stems(list->arena, documents, &used);
    for (size_t i = 0; i < approvals->count; i++) {
        const struct json_value *kind = approvals->valid[i].fields[APPROVAL_KIND];
        const struct json_value *stem = approvals->valid[i].fields[APPROVAL_STEM];
        if (kind->kind == JSON_STRING && stem_is_used(&used, stem)) {
            list->items[list->count++] = (struct assumption){text_of("approval"), kind->string, text_of("")};
        }
    }
}

static void add_not_run_entries(struct assumption_list *list, const struct json_value *checks)
{
    for (size_t i = 0; checks != NULL && checks->kind == JSON_ARRAY && i < checks->count; i++) {
        const struct json_value *record = checks->items[i];
        const struct json_value *applies = json_get_literal(record, "applies");
        const struct json_value *key = json_get_literal(record, "key");
        const struct json_value *fact = json_get_literal(record, "fact");
        bool valid = key != NULL && key->kind == JSON_STRING && fact != NULL && fact->kind == JSON_STRING;
        if (valid && (json_is_string(applies, "no") || json_is_string(applies, "unknown"))) {
            list->items[list->count++] = (struct assumption){text_of("not-run"), key->string, fact->string};
        }
    }
}

static size_t raw_capacity(const struct gate_documents *documents, const struct approval_set *approvals, const struct json_value *checks)
{
    size_t total = checks != NULL && checks->kind == JSON_ARRAY ? checks->count : 0;
    total += approvals != NULL ? approvals->count : 0;
    for (size_t i = 0; i < documents->order->count; i++) {
        const struct json_value *findings = documents->items[i] == NULL ? NULL : json_get_literal(documents->items[i], "findings");
        total += findings != NULL && findings->kind == JSON_ARRAY ? findings->count : 0;
    }
    return total + 1;
}

static int compare_assumptions(const void *left, const void *right)
{
    const struct assumption *first = left;
    const struct assumption *second = right;
    int by_kind = text_compare(first->kind, second->kind);
    return by_kind != 0 ? by_kind : text_compare(first->name, second->name);
}

static bool same_key(const struct assumption *first, const struct assumption *second)
{
    return text_equal(first->kind, second->kind) && text_equal(first->name, second->name);
}

static struct json_value *make_entry(struct arena *arena, const struct assumption *item, long long count)
{
    struct json_value *entry = json_new(arena, JSON_OBJECT);
    json_put_literal(arena, entry, "kind", json_string(arena, item->kind));
    json_put_literal(arena, entry, "name", json_string(arena, item->name));
    if (text_is(item->kind, "not-run")) {
        json_put_literal(arena, entry, "reason", json_string(arena, item->reason));
    } else {
        json_put_literal(arena, entry, "count", json_integer(arena, count));
    }
    return entry;
}

static struct json_value *pack_assumptions(struct arena *arena, const struct assumption_list *list)
{
    struct json_value *result = json_new(arena, JSON_ARRAY);
    size_t index = 0;
    while (index < list->count) {
        size_t end = index + 1;
        while (end < list->count && same_key(&list->items[index], &list->items[end])) {
            end++;
        }
        json_append(arena, result, make_entry(arena, &list->items[index], (long long)(end - index)));
        index = end;
    }
    return result;
}

struct json_value *verdict_assumptions_build(struct arena *arena, const struct gate_documents *documents, const struct approval_set *approvals,
                                             const struct json_value *checks)
{
    struct assumption_list list = {arena, arena_allocate(arena, raw_capacity(documents, approvals, checks) * sizeof *list.items), 0};
    for (size_t i = 0; i < documents->order->count; i++) {
        add_baseline_entries(&list, documents->order->items[i], documents->items[i]);
    }
    add_approval_entries(&list, documents, approvals);
    add_not_run_entries(&list, checks);
    if (list.count > 1) {
        qsort(list.items, list.count, sizeof *list.items, compare_assumptions);
    }
    return pack_assumptions(arena, &list);
}

static void add_problem(struct arena *arena, struct json_value *problems, const char *message)
{
    json_append(arena, problems, json_literal(arena, message));
}

static bool is_nonempty_string(const struct json_value *value)
{
    return value != NULL && value->kind == JSON_STRING && value->string.length > 0;
}

static bool is_entry_shape(const struct json_value *entry)
{
    static const char *const counted[] = {"count", "kind", "name"};
    static const char *const unrun[] = {"kind", "name", "reason"};
    const struct json_value *kind = entry->kind == JSON_OBJECT ? json_get_literal(entry, "kind") : NULL;
    if (kind == NULL || !is_nonempty_string(json_get_literal(entry, "name"))) {
        return false;
    }
    if (json_is_string(kind, "not-run")) {
        return pycheck_exact_keys(entry, (struct name_list){unrun, 3}) && is_nonempty_string(json_get_literal(entry, "reason"));
    }
    const struct json_value *count = json_get_literal(entry, "count");
    bool counted_kind = json_is_string(kind, "approval") || json_is_string(kind, "baseline");
    return counted_kind && pycheck_exact_keys(entry, (struct name_list){counted, 3}) && json_is_integer(count) && count->integer >= 1;
}

static bool strictly_before(const struct json_value *previous, const struct json_value *entry)
{
    struct assumption left = {json_get_literal(previous, "kind")->string, json_get_literal(previous, "name")->string, text_of("")};
    struct assumption right = {json_get_literal(entry, "kind")->string, json_get_literal(entry, "name")->string, text_of("")};
    return compare_assumptions(&left, &right) < 0;
}

static bool check_entries_and_order(struct arena *arena, const struct json_value *assumptions, struct json_value *problems)
{
    const struct json_value *previous = NULL;
    for (size_t i = 0; i < assumptions->count; i++) {
        const struct json_value *entry = assumptions->items[i];
        if (!is_entry_shape(entry)) {
            add_problem(arena, problems, "core.assumptions has a malformed entry");
            return false;
        }
        if (previous != NULL && !strictly_before(previous, entry)) {
            add_problem(arena, problems, "core.assumptions is not sorted and unique");
            return false;
        }
        previous = entry;
    }
    return true;
}

static struct json_value *expected_not_run(struct arena *arena, const struct json_value *checks)
{
    struct assumption_list list = {arena, arena_allocate(arena, (checks->count + 1) * sizeof *list.items), 0};
    add_not_run_entries(&list, checks);
    if (list.count > 1) {
        qsort(list.items, list.count, sizeof *list.items, compare_assumptions);
    }
    return pack_assumptions(arena, &list);
}

static void check_not_run(struct arena *arena, const struct json_value *core, const struct json_value *assumptions, struct json_value *problems)
{
    const struct json_value *checks = json_get_literal(core, "checks");
    if (checks == NULL || checks->kind != JSON_ARRAY) {
        return;
    }
    struct json_value *actual = json_new(arena, JSON_ARRAY);
    for (size_t i = 0; i < assumptions->count; i++) {
        if (json_is_string(json_get_literal(assumptions->items[i], "kind"), "not-run")) {
            json_append(arena, actual, assumptions->items[i]);
        }
    }
    if (!pyvalue_equal(actual, expected_not_run(arena, checks))) {
        add_problem(arena, problems, "core.assumptions not-run entries do not follow from core.checks");
    }
}

static long long gate_index(const struct json_value *gates, struct text wanted)
{
    for (size_t i = 0; i < gates->count; i++) {
        const struct json_value *gate_id = json_get_literal(gates->items[i], "id");
        if (gate_id != NULL && gate_id->kind == JSON_STRING && text_equal(gate_id->string, wanted)) {
            return (long long)i;
        }
    }
    return -1;
}

static bool fail_baseline(const struct baseline_check *check, const char *message)
{
    add_problem(check->arena, check->problems, message);
    return false;
}

static bool baseline_gate(const struct baseline_check *check, struct text name, long long *index)
{
    const char *colon = memchr(name.bytes, ':', name.length);
    if (colon == NULL || colon == name.bytes || (size_t)(colon - name.bytes) + 1 >= name.length) {
        return fail_baseline(check, "core.assumptions has a malformed baseline name");
    }
    *index = gate_index(check->gates, (struct text){name.bytes, (size_t)(colon - name.bytes)});
    return *index >= 0 || fail_baseline(check, "core.assumptions lists a baseline for an unknown gate");
}

static bool add_baseline_count(const struct baseline_check *check, const struct json_value *entry)
{
    long long index = -1;
    if (!baseline_gate(check, json_get_literal(entry, "name")->string, &index)) {
        return false;
    }
    const struct json_value *gate = check->gates->items[index];
    const struct json_value *status = json_get_literal(gate, "status");
    const struct json_value *findings = json_get_literal(gate, "findings_count");
    long long count = json_get_literal(entry, "count")->integer;
    if (!json_is_string(status, baselines_gate_status) && !json_is_string(status, "FAIL")) {
        return fail_baseline(check, "core.assumptions lists a baseline for a gate that has none");
    }
    if (!json_is_integer(findings) || count > findings->integer - check->totals[index]) {
        return fail_baseline(check, "core.assumptions baseline count exceeds gate findings_count");
    }
    check->totals[index] += count;
    return true;
}

static void check_baselines(struct arena *arena, const struct json_value *core, const struct json_value *assumptions, struct json_value *problems)
{
    const struct json_value *gates = json_get_literal(core, "gates");
    if (gates == NULL || gates->kind != JSON_ARRAY) {
        return;
    }
    long long *totals = arena_allocate(arena, (gates->count + 1) * sizeof *totals);
    memset(totals, 0, (gates->count + 1) * sizeof *totals);
    struct baseline_check check = {arena, gates, totals, problems};
    bool good = true;
    for (size_t i = 0; i < assumptions->count; i++) {
        if (json_is_string(json_get_literal(assumptions->items[i], "kind"), "baseline")) {
            good = add_baseline_count(&check, assumptions->items[i]) && good;
        }
    }
    for (size_t i = 0; good && i < gates->count; i++) {
        if (json_is_string(json_get_literal(gates->items[i], "status"), baselines_gate_status) && totals[i] == 0) {
            add_problem(arena, problems, "core.assumptions omits a BASELINED gate");
            return;
        }
    }
}

static void check_approvals(struct arena *arena, const struct json_value *core, const struct json_value *assumptions, struct json_value *problems)
{
    const struct json_value *inputs = json_get_literal(core, "inputs");
    const struct json_value *digest = inputs != NULL && inputs->kind == JSON_OBJECT ? json_get_literal(inputs, "approvals_sha256") : NULL;
    if (inputs == NULL || inputs->kind != JSON_OBJECT || (digest != NULL && digest->kind != JSON_NULL)) {
        return;
    }
    for (size_t i = 0; i < assumptions->count; i++) {
        if (json_is_string(json_get_literal(assumptions->items[i], "kind"), "approval")) {
            add_problem(arena, problems, "core.assumptions lists used approvals without approvals_sha256");
            return;
        }
    }
}

void verdict_assumptions_recheck(struct arena *arena, const struct json_value *core, long long format, struct json_value *problems)
{
    const struct json_value *assumptions = json_get_literal(core, "assumptions");
    if (assumptions == NULL) {
        if (format >= VERDICT_FORMAT_THREE) {
            add_problem(arena, problems, "core has no assumptions");
        }
        return;
    }
    if (assumptions->kind != JSON_ARRAY) {
        add_problem(arena, problems, "core.assumptions is not an array");
        return;
    }
    if (!check_entries_and_order(arena, assumptions, problems)) {
        return;
    }
    check_not_run(arena, core, assumptions, problems);
    check_baselines(arena, core, assumptions, problems);
    check_approvals(arena, core, assumptions, problems);
}
