#include "structure_decide.h"

#include "buffer.h"

#include <stdlib.h>
#include <string.h>

struct house_row {
    const struct structure *owner;
    struct text file;
    struct json_value *line;
    const char *rule;
    struct text name;
    struct text detail;
    bool fixed;
};

struct house_table {
    struct arena *arena;
    struct house_row *slots;
    size_t capacity;
    size_t count;
};

struct file_memo {
    struct text file;
    bool has;
    bool checked;
};

static bool under_prefix(struct text path, struct text prefix)
{
    return text_equal(path, prefix) || (text_starts_with(path, prefix) && path.bytes[prefix.length] == '/');
}

static size_t longest_match(const struct text_set *prefixes, struct text path)
{
    size_t best = 0;
    for (size_t index = 0; index < prefixes->count; index++) {
        struct text prefix = prefixes->items[index];
        if (prefix.length > best && under_prefix(path, prefix)) {
            best = prefix.length;
        }
    }
    return best;
}

static bool file_checked(const struct structure_policy *policy, struct file_memo *memo, struct text path)
{
    if (!memo->has || !text_equal(memo->file, path)) {
        size_t yes = longest_match(&policy->house_rules, path);
        *memo = (struct file_memo){path, true, yes > 0 && yes > longest_match(&policy->house_rules_exempt, path)};
    }
    return memo->checked;
}

static bool same_house(const struct house_row *first, const struct house_row *second)
{
    return text_equal(first->file, second->file) && structure_line_compare(first->line, second->line) == 0 &&
           strcmp(first->rule, second->rule) == 0 && text_equal(first->name, second->name) && text_equal(first->detail, second->detail);
}

static size_t mix_hash(size_t hash, struct text value)
{
    for (size_t index = 0; index < value.length; index++) {
        hash = (hash * 131u) + (unsigned char)value.bytes[index];
    }
    return hash;
}

static size_t row_slot(const struct house_row *slots, size_t capacity, const struct house_row *row)
{
    size_t hash = (size_t)(row->line != NULL ? row->line->integer : 0);
    hash = mix_hash(hash * 131u + 1u, row->file);
    hash = mix_hash(hash * 131u + 2u, text_of(row->rule));
    hash = mix_hash(hash * 131u + 3u, row->name);
    size_t slot = mix_hash(hash * 131u + 4u, row->detail) & (capacity - 1);
    while (slots[slot].owner != NULL && !same_house(&slots[slot], row)) {
        slot = (slot + 1) & (capacity - 1);
    }
    return slot;
}

static void grow_house(struct house_table *table)
{
    size_t old_cap = table->capacity;
    struct house_row *old = table->slots;
    table->capacity = old_cap == 0 ? 64 : old_cap * 2;
    table->slots = arena_allocate(table->arena, table->capacity * sizeof *table->slots);
    memset(table->slots, 0, table->capacity * sizeof *table->slots);
    for (size_t index = 0; index < old_cap; index++) {
        if (old[index].owner != NULL) {
            table->slots[row_slot(table->slots, table->capacity, &old[index])] = old[index];
        }
    }
}

static bool label_owns_file(struct text label, struct text file)
{
    size_t start = text_starts_with(label, text_of("//")) ? 2 : 0;
    size_t colon = start;
    while (colon < label.length && label.bytes[colon] != ':') {
        colon++;
    }
    struct text pkg = colon < label.length ? (struct text){label.bytes + start, colon - start} : text_of("");
    return pkg.length > 0 && text_starts_with(file, pkg) && (file.length == pkg.length || file.bytes[pkg.length] == '/');
}

static int owner_rank(const struct structure *owner, struct text file)
{
    if (structure_is_exempt(owner)) {
        return 4;
    }
    if (structure_is_test_only(owner)) {
        return 3;
    }
    if (label_owns_file(owner->label, file)) {
        return 0;
    }
    return text_is(owner->kind, "c_library") ? 1 : 2;
}

static bool better_owner(const struct structure *candidate, const struct structure *current, struct text file)
{
    int left = owner_rank(candidate, file);
    int right = owner_rank(current, file);
    return left != right ? left < right : text_compare(candidate->label, current->label) < 0;
}

static void add_house(struct house_table *table, struct house_row row)
{
    if (2 * (table->count + 1) > table->capacity) {
        grow_house(table);
    }
    size_t slot = row_slot(table->slots, table->capacity, &row);
    if (table->slots[slot].owner == NULL) {
        table->slots[slot] = row;
        table->count++;
        return;
    }
    table->slots[slot].fixed = table->slots[slot].fixed || row.fixed;
    if (better_owner(row.owner, table->slots[slot].owner, row.file)) {
        table->slots[slot].owner = row.owner;
    }
}

static const char *rule_for_house(struct text kind)
{
    if (text_is(kind, "comment")) {
        return "comment";
    }
    if (text_is(kind, "macro")) {
        return "macro-in-source";
    }
    return text_is(kind, "label") || text_is(kind, "param") ? "short-name" : "typedef-without-tag";
}

static struct text detail_for_house(const char *rule, struct text kind)
{
    if (strcmp(rule, "comment") == 0 || strcmp(rule, "macro-in-source") == 0) {
        return text_of("");
    }
    return text_is(kind, "param") ? text_of("object") : kind;
}

static void scan_house_unit(struct house_table *table, const struct structure_policy *policy, const struct structure *owner,
                            const struct structure_unit *unit)
{
    struct file_memo memo = {{NULL, 0}, false, false};
    for (size_t index = 0; index < unit->house_facts.count; index++) {
        const struct structure_fact *fact = &unit->house_facts.items[index];
        if (file_checked(policy, &memo, fact->file)) {
            const char *rule = rule_for_house(fact->kind);
            add_house(table, (struct house_row){owner, fact->file, fact->line, rule, fact->name, detail_for_house(rule, fact->kind), false});
        }
    }
    for (size_t index = 0; index < unit->names.count; index++) {
        const struct structure_fact *fact = &unit->names.items[index];
        if (fact->name.length > 0 && fact->name.length < 3 && file_checked(policy, &memo, fact->file)) {
            add_house(table, (struct house_row){owner, fact->file, fact->line, "short-name", fact->name, fact->kind, fact->fixed});
        }
    }
}

static int compare_house(const void *left, const void *right)
{
    const struct house_row *first = left;
    const struct house_row *second = right;
    int order = text_compare(first->file, second->file);
    order = order != 0 ? order : structure_line_compare(first->line, second->line);
    order = order != 0 ? order : strcmp(first->rule, second->rule);
    order = order != 0 ? order : text_compare(first->name, second->name);
    order = order != 0 ? order : text_compare(first->detail, second->detail);
    return order != 0 ? order : text_compare(first->owner->label, second->owner->label);
}

static void emit_house(struct structure_model *model, const struct house_row *row)
{
    struct json_value *finding = structure_finding(model, row->rule, SEVERITY_ERROR);
    structure_put(model, finding, "module", row->owner->label);
    structure_put(model, finding, "file", row->file);
    structure_put_value(model, finding, "line", row->line);
    structure_put(model, finding, "name", row->name);
    if (row->detail.length > 0) {
        structure_put(model, finding, strcmp(row->rule, "short-name") == 0 ? "kind" : "why", row->detail);
    }
}

static void emit_house_table(struct structure_model *model, const struct house_table *table)
{
    struct house_row *rows = arena_allocate(model->arena, table->count * sizeof *rows);
    for (size_t index = 0, used = 0; index < table->capacity; index++) {
        if (table->slots[index].owner != NULL) {
            rows[used++] = table->slots[index];
        }
    }
    qsort(rows, table->count, sizeof *rows, compare_house);
    for (size_t index = 0; index < table->count; index++) {
        if (!rows[index].fixed) {
            emit_house(model, &rows[index]);
        }
    }
}

static bool fail_unscanned(struct structure_model *model, struct text src, struct text file)
{
    struct buffer message;
    buffer_start(&message, model->arena);
    buffer_add_string(&message, "structure: unit ");
    buffer_add_text(&message, src);
    buffer_add_string(&message, " covers ");
    buffer_add_text(&message, file);
    buffer_add_string(&message, " under house_rules without --house-rules yes");
    return judge_internal_error(model->context, buffer_text(&message));
}

static bool check_unit_scanned(struct structure_model *model, const struct structure_policy *policy, const struct structure_unit *unit)
{
    if (unit->generated || unit->house_rules) {
        return true;
    }
    struct file_memo memo = {{NULL, 0}, false, false};
    for (size_t index = 0; index < unit->file_count; index++) {
        if (file_checked(policy, &memo, unit->files[index].path)) {
            return fail_unscanned(model, unit->src, unit->files[index].path);
        }
    }
    return true;
}

static bool unit_has_prefix(const struct structure *owner, const struct structure_unit *unit, const struct structure_policy *policy,
                            struct text prefix)
{
    struct file_memo memo = {{NULL, 0}, false, false};
    for (size_t index = 0; index < unit->file_count; index++) {
        struct text path = unit->files[index].path;
        bool own = text_equal(path, unit->src) || label_owns_file(owner->label, path);
        if (own && under_prefix(path, prefix) && file_checked(policy, &memo, path)) {
            return true;
        }
    }
    return false;
}

static bool prefix_has_file(const struct structure_set *set, const struct structure_policy *policy, struct text prefix)
{
    for (size_t mod = 0; mod < set->count; mod++) {
        for (size_t unit = 0; unit < set->items[mod].unit_count; unit++) {
            if (unit_has_prefix(&set->items[mod], &set->items[mod].units[unit], policy, prefix)) {
                return true;
            }
        }
    }
    return false;
}

static void unused_prefixes(struct structure_model *model, const struct structure_set *set, const struct structure_policy *policy)
{
    for (size_t index = 0; index < policy->house_rules.count; index++) {
        struct text prefix = policy->house_rules.items[index];
        if (!prefix_has_file(set, policy, prefix)) {
            structure_put(model, structure_finding(model, "policy-module-without-facts", SEVERITY_ERROR), "module", prefix);
        }
    }
}

bool structure_house_findings(struct structure_model *model, const struct structure_set *set, const struct structure_policy *policy)
{
    if (policy->house_rules.count == 0) {
        return true;
    }
    unused_prefixes(model, set, policy);
    struct house_table table = {model->arena, NULL, 0, 0};
    for (size_t mod = 0; mod < set->count; mod++) {
        for (size_t unit = 0; unit < set->items[mod].unit_count; unit++) {
            const struct structure_unit *entry = &set->items[mod].units[unit];
            if (!check_unit_scanned(model, policy, entry)) {
                return false;
            }
            scan_house_unit(&table, policy, &set->items[mod], entry);
        }
    }
    if (table.count > 0) {
        emit_house_table(model, &table);
    }
    return true;
}
