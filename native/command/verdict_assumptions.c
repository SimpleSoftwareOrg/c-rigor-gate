#include "verdict_assumptions.h"

#include "baselines.h"
#include "buffer.h"
#include "judge.h"
#include "pycheck.h"
#include "pyvalue.h"
#include "text_set.h"
#include "verdict_bounds.h"
#include "verdict_inputs.h"

#include <stdlib.h>
#include <string.h>

struct assumption {
    struct text kind;
    struct text name;
    struct text reason;
    long long count;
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

static bool is_nonempty_string(const struct json_value *value)
{
    return value != NULL && value->kind == JSON_STRING && value->string.length > 0;
}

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
            list->items[list->count++] = (struct assumption){text_of("baseline"), baseline_name(list->arena, gate, finding),
                                                              text_of(""), 0};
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
            list->items[list->count++] = (struct assumption){text_of("approval"), kind->string, text_of(""), 0};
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
            list->items[list->count++] = (struct assumption){text_of("not-run"), key->string, fact->string, 0};
        }
    }
}

static bool proof_bound_entry(struct judge_context *context, struct assumption_list *list, const struct json_value *finding)
{
    const struct json_value *path = json_get_literal(finding, "path");
    const struct json_value *function = json_get_literal(finding, "function");
    const struct json_value *unwind = json_get_literal(finding, "unwind");
    bool shaped = is_nonempty_string(path) && is_nonempty_string(function) && json_is_integer(unwind) &&
                  unwind->integer >= 0;
    if (!shaped) {
        return judge_internal_error(context, text_of("promise-weaker: a proved promise lacks its path, function or unwind"));
    }
    struct buffer name;
    buffer_start(&name, context->arena);
    buffer_add_text(&name, path->string);
    buffer_add_byte(&name, ':');
    buffer_add_text(&name, function->string);
    list->items[list->count++] = (struct assumption){text_of("proof-bound"), buffer_text(&name), text_of(""), unwind->integer};
    return true;
}

static bool add_proof_bound_entries(struct judge_context *context, struct assumption_list *list, const struct json_value *document)
{
    const struct json_value *findings = document == NULL ? NULL : json_get_literal(document, "findings");
    for (size_t index = 0; findings != NULL && findings->kind == JSON_ARRAY && index < findings->count; index++) {
        const struct json_value *finding = findings->items[index];
        bool proved = json_is_string(json_get_literal(finding, "rule"), "promise-proved") &&
                      json_is_string(json_get_literal(finding, "severity"), "info");
        if (proved && !proof_bound_entry(context, list, finding)) {
            return false;
        }
    }
    return true;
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

static bool bounds_conflict(struct judge_context *context, struct text name, long long first, long long other)
{
    struct buffer message;
    buffer_start(&message, context->arena);
    buffer_add_string(&message, "core.assumptions has two bounds for proof-bound ");
    buffer_add_text(&message, name);
    buffer_add_string(&message, ": ");
    buffer_add_signed(&message, first);
    buffer_add_string(&message, " and ");
    buffer_add_signed(&message, other);
    return judge_internal_error(context, buffer_text(&message));
}

static bool same_bounds(struct judge_context *context, const struct assumption_list *list, size_t start, size_t end)
{
    for (size_t index = start + 1; index < end; index++) {
        long long first = list->items[start].count;
        long long other = list->items[index].count;
        if (first != other && context != NULL) {
            return bounds_conflict(context, list->items[start].name, first, other);
        }
        if (first != other) {
            return false;
        }
    }
    return true;
}

static struct json_value *pack_assumptions(struct arena *arena, const struct assumption_list *list,
                                           struct judge_context *context, bool *good)
{
    struct json_value *result = json_new(arena, JSON_ARRAY);
    size_t index = 0;
    while (index < list->count) {
        size_t end = index + 1;
        while (end < list->count && same_key(&list->items[index], &list->items[end])) {
            end++;
        }
        long long count = (long long)(end - index);
        if (text_is(list->items[index].kind, "proof-bound")) {
            if (!same_bounds(context, list, index, end)) {
                *good = false;
                return NULL;
            }
            count = list->items[index].count;
        }
        json_append(arena, result, make_entry(arena, &list->items[index], count));
        index = end;
    }
    return result;
}

static bool collect_assumptions(struct judge_context *context, struct assumption_list *list, const struct gate_documents *documents)
{
    for (size_t index = 0; index < documents->order->count; index++) {
        add_baseline_entries(list, documents->order->items[index], documents->items[index]);
        if (text_is(documents->order->items[index], "promise-weaker") &&
            !add_proof_bound_entries(context, list, documents->items[index])) {
            return false;
        }
    }
    return true;
}

struct json_value *verdict_assumptions_build(struct judge_context *context, const struct gate_documents *documents,
                                             const struct approval_set *approvals, const struct json_value *checks)
{
    struct arena *arena = context->arena;
    struct assumption_list list = {arena, arena_allocate(arena, raw_capacity(documents, approvals, checks) * sizeof *list.items), 0};
    if (!collect_assumptions(context, &list, documents)) {
        return NULL;
    }
    add_approval_entries(&list, documents, approvals);
    add_not_run_entries(&list, checks);
    if (list.count > 1) {
        qsort(list.items, list.count, sizeof *list.items, compare_assumptions);
    }
    bool good = true;
    struct json_value *packed = pack_assumptions(arena, &list, context, &good);
    return good ? packed : NULL;
}

static void add_problem(struct arena *arena, struct json_value *problems, const char *message)
{
    json_append(arena, problems, json_literal(arena, message));
}

static bool is_counted_kind(const struct json_value *kind)
{
    return json_is_string(kind, "approval") || json_is_string(kind, "baseline") || json_is_string(kind, "proof-bound");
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
    return is_counted_kind(kind) && pycheck_exact_keys(entry, (struct name_list){counted, 3}) &&
           json_is_integer(count) && count->integer >= 1;
}

static bool strictly_before(const struct json_value *previous, const struct json_value *entry)
{
    struct assumption left = {json_get_literal(previous, "kind")->string, json_get_literal(previous, "name")->string, text_of(""), 0};
    struct assumption right = {json_get_literal(entry, "kind")->string, json_get_literal(entry, "name")->string, text_of(""), 0};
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
    bool good = true;
    struct json_value *packed = pack_assumptions(arena, &list, NULL, &good);
    return good ? packed : NULL;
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
    verdict_bounds_recheck(arena, core, assumptions, problems);
}
