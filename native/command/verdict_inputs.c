#include "verdict_inputs.h"

#include "pycheck.h"
#include "pyrepr.h"
#include "text_set.h"
#include "verdict_pins.h"

#include <string.h>

enum input_kind { INPUT_SHA256, INPUT_COMMIT, INPUT_BOOLEAN, INPUT_TIER, INPUT_PRODUCT, INPUT_OPTIONAL_SHA256, INPUT_PROMISE_FILES };
enum { COMMIT_DIGITS = 40, SHA256_DIGITS = 64 };

struct input_key {
    const char *name;
    enum input_kind kind;
    long long since;
};

static const struct input_key input_keys[] = {
    {"allowed_signers_sha256", INPUT_SHA256, VERDICT_FORMAT_FIRST},
    {"approvals_sha256", INPUT_OPTIONAL_SHA256, VERDICT_FORMAT_FIRST},
    {"base", INPUT_COMMIT, VERDICT_FORMAT_FIRST},
    {"baselines_sha256", INPUT_OPTIONAL_SHA256, VERDICT_FORMAT_FIRST},
    {"buck2_sha256", INPUT_SHA256, VERDICT_FORMAT_FIRST},
    {"buckconfig_sha256", INPUT_SHA256, VERDICT_FORMAT_FIRST},
    {"check_classes_sha256", INPUT_SHA256, VERDICT_FORMAT_FIRST},
    {"expected_tests_previous_sha256", INPUT_OPTIONAL_SHA256, VERDICT_FORMAT_FIRST},
    {"expected_tests_sha256", INPUT_SHA256, VERDICT_FORMAT_FIRST},
    {"fuzz_regressions_sha256", INPUT_OPTIONAL_SHA256, VERDICT_FORMAT_FIRST},
    {"gate_clean", INPUT_BOOLEAN, VERDICT_FORMAT_FIRST},
    {"gate_sha", INPUT_COMMIT, VERDICT_FORMAT_FIRST},
    {"head", INPUT_COMMIT, VERDICT_FORMAT_FIRST},
    {"llvm_sha256", INPUT_SHA256, VERDICT_FORMAT_FIRST},
    {"merge_base", INPUT_COMMIT, VERDICT_FORMAT_FIRST},
    {"oracle_excluded_sha256", INPUT_OPTIONAL_SHA256, VERDICT_FORMAT_FIRST},
    {"oracle_normalise_sha256", INPUT_OPTIONAL_SHA256, VERDICT_FORMAT_FIRST},
    {"oracle_policy_sha256", INPUT_OPTIONAL_SHA256, VERDICT_FORMAT_FIRST},
    {"oracle_sha256", INPUT_OPTIONAL_SHA256, VERDICT_FORMAT_FIRST},
    {"order_sha256", INPUT_SHA256, VERDICT_FORMAT_FIRST},
    {"perf_sha256", INPUT_OPTIONAL_SHA256, VERDICT_FORMAT_FIRST},
    {"policy_sha256", INPUT_SHA256, VERDICT_FORMAT_FIRST},
    {"product", INPUT_PRODUCT, VERDICT_FORMAT_FIRST},
    {"product_toml_sha256", INPUT_SHA256, VERDICT_FORMAT_FIRST},
    {"promise_files", INPUT_PROMISE_FILES, VERDICT_FORMAT_FOUR},
    {"ram_budget_sha256", INPUT_OPTIONAL_SHA256, VERDICT_FORMAT_FIRST},
    {"sim_regressions_sha256", INPUT_OPTIONAL_SHA256, VERDICT_FORMAT_FIRST},
    {"sim_salt_id", INPUT_OPTIONAL_SHA256, VERDICT_FORMAT_FIRST},
    {"sim_seed_digest", INPUT_OPTIONAL_SHA256, VERDICT_FORMAT_FIRST},
    {"sim_spec_sha256", INPUT_OPTIONAL_SHA256, VERDICT_FORMAT_FIRST},
    {"sysroot_sha256", INPUT_SHA256, VERDICT_FORMAT_FIRST},
    {"task_sha256", INPUT_SHA256, VERDICT_FORMAT_FIRST},
    {"tier", INPUT_TIER, VERDICT_FORMAT_FIRST},
    {"toolchain_buck_sha256", INPUT_SHA256, VERDICT_FORMAT_FIRST},
    {"uncached", INPUT_BOOLEAN, VERDICT_FORMAT_FIRST},
    {"witness_sha256", INPUT_OPTIONAL_SHA256, VERDICT_FORMAT_FIRST},
    {"worker_image_sha256", INPUT_SHA256, VERDICT_FORMAT_FIRST},
};
enum { INPUT_KEY_COUNT = sizeof input_keys / sizeof input_keys[0] };

static const struct input_key hash_keys[] = {
    {"architecture_sha256", INPUT_OPTIONAL_SHA256, VERDICT_FORMAT_FIRST},
    {"decoupling_baseline_sha256", INPUT_OPTIONAL_SHA256, VERDICT_FORMAT_FIRST},
    {"decoupling_sha256", INPUT_OPTIONAL_SHA256, VERDICT_FORMAT_FIRST},
};
enum { HASH_KEY_COUNT = sizeof hash_keys / sizeof hash_keys[0] };

const char *const verdict_tiers[] = {"merge", "nightly"};

static bool is_hex(const struct json_value *value, size_t digits)
{
    if (value == NULL || value->kind != JSON_STRING || value->string.length != digits) {
        return false;
    }
    for (size_t i = 0; i < digits; i++) {
        char byte = value->string.bytes[i];
        if (!((byte >= '0' && byte <= '9') || (byte >= 'a' && byte <= 'f'))) {
            return false;
        }
    }
    return true;
}

static bool is_tier(const struct json_value *value)
{
    return value != NULL && (json_is_string(value, verdict_tiers[0]) || json_is_string(value, verdict_tiers[1]));
}

static bool is_named(const struct json_value *value)
{
    return value != NULL && value->kind == JSON_STRING && value->string.length > 0;
}

static bool is_blob_or_null(const struct json_value *value)
{
    return value != NULL && (value->kind == JSON_NULL || is_hex(value, COMMIT_DIGITS));
}

static bool promise_entry_ok(const struct json_value *entry)
{
    static const char *const keys[] = {"base_blob", "blob", "path"};
    if (entry->kind != JSON_OBJECT || !pycheck_exact_keys(entry, (struct name_list){keys, 3})) {
        return false;
    }
    const struct json_value *path = json_get_literal(entry, "path");
    const struct json_value *blob = json_get_literal(entry, "blob");
    const struct json_value *base = json_get_literal(entry, "base_blob");
    bool has_blob = blob != NULL && blob->kind != JSON_NULL;
    bool has_base = base != NULL && base->kind != JSON_NULL;
    return is_named(path) && is_blob_or_null(blob) && is_blob_or_null(base) && (has_blob || has_base);
}

static bool promise_list_ok(const struct json_value *value)
{
    if (value == NULL || value->kind != JSON_ARRAY) {
        return false;
    }
    const struct json_value *previous = NULL;
    for (size_t i = 0; i < value->count; i++) {
        const struct json_value *entry = value->items[i];
        if (!promise_entry_ok(entry)) {
            return false;
        }
        if (previous != NULL && text_compare(json_get_literal(previous, "path")->string, json_get_literal(entry, "path")->string) >= 0) {
            return false;
        }
        previous = entry;
    }
    return true;
}

static bool promise_files_ok(const struct json_value *value, bool assemble_passed)
{
    if (value == NULL) {
        return false;
    }
    if (value->kind == JSON_NULL) {
        return !assemble_passed;
    }
    return promise_list_ok(value);
}

bool verdict_assemble_passed(const struct json_value *core)
{
    const struct json_value *gates = json_get_literal(core, "gates");
    if (gates == NULL || gates->kind != JSON_ARRAY) {
        return false;
    }
    for (size_t i = 0; i < gates->count; i++) {
        const struct json_value *gate = gates->items[i];
        if (!json_is_string(json_get_literal(gate, "id"), "assemble")) {
            continue;
        }
        const struct json_value *status = json_get_literal(gate, "status");
        return json_is_string(status, "PASS") || json_is_string(status, "BASELINED");
    }
    return false;
}

static bool fits(enum input_kind kind, const struct json_value *value, bool assemble_passed)
{
    switch (kind) {
    case INPUT_COMMIT:
        return is_hex(value, COMMIT_DIGITS);
    case INPUT_BOOLEAN:
        return value != NULL && (value->kind == JSON_TRUE || value->kind == JSON_FALSE);
    case INPUT_TIER:
        return is_tier(value);
    case INPUT_PRODUCT:
        return is_named(value);
    case INPUT_PROMISE_FILES:
        return promise_files_ok(value, assemble_passed);
    case INPUT_SHA256:
    case INPUT_OPTIONAL_SHA256:
    default:
        return is_hex(value, SHA256_DIGITS);
    }
}

static bool is_absent(const struct input_key *key, const struct json_value *value)
{
    return key->kind == INPUT_OPTIONAL_SHA256 && (value == NULL || value->kind == JSON_NULL);
}

struct key_table {
    const struct input_key *keys;
    size_t count;
};

static struct key_table table_of(size_t part)
{
    return part == 0 ? (struct key_table){input_keys, INPUT_KEY_COUNT} : (struct key_table){hash_keys, HASH_KEY_COUNT};
}

static size_t parts_of(long long format)
{
    return format >= VERDICT_FORMAT_TWO ? 2 : 1;
}

struct missing_list {
    struct arena *arena;
    const struct json_value *inputs;
    struct json_value *missing;
    bool assemble_passed;
};

static void add_missing(struct missing_list *list, struct key_table table)
{
    for (size_t i = 0; i < table.count; i++) {
        const struct input_key *key = &table.keys[i];
        const struct json_value *value = json_get_literal(list->inputs, key->name);
        if (!is_absent(key, value) && !fits(key->kind, value, list->assemble_passed)) {
            json_append(list->arena, list->missing, json_literal(list->arena, key->name));
        }
    }
}

static struct key_table kind_only(struct arena *arena, struct key_table table, bool optional, long long format)
{
    struct input_key *chosen = arena_allocate(arena, (table.count + 1) * sizeof *chosen);
    size_t count = 0;
    for (size_t i = 0; i < table.count; i++) {
        if ((table.keys[i].kind == INPUT_OPTIONAL_SHA256) == optional && table.keys[i].since <= format) {
            chosen[count++] = table.keys[i];
        }
    }
    return (struct key_table){chosen, count};
}

struct json_value *verdict_inputs_missing(struct arena *arena, const struct json_value *inputs, long long format,
                                          bool assemble_passed)
{
    struct json_value *missing = json_new(arena, JSON_ARRAY);
    struct missing_list list = {arena, inputs, missing, assemble_passed};
    for (size_t optional = 0; optional < 2; optional++) {
        for (size_t part = 0; part < parts_of(format); part++) {
            add_missing(&list, kind_only(arena, table_of(part), optional == 1, format));
        }
    }
    return missing;
}

static struct text_set known_keys(struct arena *arena, long long format)
{
    const char *names[INPUT_KEY_COUNT + HASH_KEY_COUNT];
    size_t count = 0;
    for (size_t part = 0; part < parts_of(format); part++) {
        struct key_table table = table_of(part);
        for (size_t i = 0; i < table.count; i++) {
            if (table.keys[i].since <= format) {
                names[count++] = table.keys[i].name;
            }
        }
    }
    return text_set_of_literals(arena, names, count);
}


static struct text_set keys_of(struct arena *arena, const struct json_value *object)
{
    struct text *names = arena_allocate(arena, (object->count + 1) * sizeof *names);
    for (size_t i = 0; i < object->count; i++) {
        names[i] = object->members[i].key;
    }
    struct text_set set;
    text_set_build(arena, names, object->count, &set);
    return set;
}

static struct json_value *wrong_keys(struct arena *arena, const struct json_value *inputs, long long format)
{
    struct text_set known = known_keys(arena, format);
    struct text_set given = keys_of(arena, inputs);
    struct text_set absent = text_set_minus(arena, &known, &given);
    struct text_set unknown = text_set_minus(arena, &given, &known);
    struct text_set wrong = text_set_join(arena, &absent, &unknown);
    struct json_value *list = json_new(arena, JSON_ARRAY);
    for (size_t i = 0; i < wrong.count; i++) {
        json_append(arena, list, json_string(arena, wrong.items[i]));
    }
    return list;
}

bool verdict_inputs_complete(struct arena *arena, const struct json_value *inputs, long long format)
{
    return inputs->kind == JSON_OBJECT && wrong_keys(arena, inputs, format)->count == 0;
}

const struct json_value *verdict_metadata(const struct gate_documents *documents, const char *gate)
{
    for (size_t i = 0; i < documents->order->count; i++) {
        if (documents->items[i] != NULL && text_is(documents->order->items[i], gate)) {
            return json_get_literal(documents->items[i], "metadata");
        }
    }
    return NULL;
}

struct building {
    struct arena *arena;
    struct json_value *inputs;
};

static void put(const struct building *building, const char *key, struct json_value *value)
{
    json_put_literal(building->arena, building->inputs, key, value != NULL ? value : json_new(building->arena, JSON_NULL));
}

static void put_commit(const struct building *building, const struct json_value *clone, const char *key)
{
    struct json_value *value = json_get_literal(clone, key);
    put(building, key, is_hex(value, COMMIT_DIGITS) ? value : NULL);
}

static struct json_value *worker_image(struct arena *arena, const struct json_value *assemble)
{
    static const char prefix[] = "sha256:";
    const struct json_value *image = json_get_literal(assemble, "worker_image");
    if (image == NULL || image->kind != JSON_STRING || !text_starts_with(image->string, text_of(prefix))) {
        return NULL;
    }
    return json_string(arena, (struct text){image->string.bytes + strlen(prefix), image->string.length - strlen(prefix)});
}

static void put_facts(const struct building *building, const struct verdict_facts *facts)
{
    struct arena *arena = building->arena;
    put(building, "gate_sha", json_string(arena, facts->gate_commit));
    put(building, "gate_clean", json_boolean(arena, facts->gate_clean));
    put(building, "product", json_string(arena, facts->product));
    put(building, "uncached", json_boolean(arena, facts->uncached));
    put(building, "tier", json_string(arena, facts->tier.length > 0 ? facts->tier : text_of("nightly")));
}

static void put_pins(const struct building *building, const struct verdict_pins *pins)
{
    put(building, "buckconfig_sha256", pins->buckconfig);
    put(building, "toolchain_buck_sha256", pins->toolchain_buck);
    put(building, "llvm_sha256", pins->llvm);
    put(building, "sysroot_sha256", pins->sysroot);
    put(building, "buck2_sha256", pins->buck2);
}

static bool refuse_incomplete(struct pyaccess access, const struct json_value *inputs)
{
    const struct json_value *wrong = wrong_keys(access.arena, inputs, VERDICT_FORMAT);
    if (wrong->count == 0) {
        return true;
    }
    struct buffer message;
    buffer_start(&message, access.arena);
    buffer_add_string(&message, "verdict inputs are incomplete: ");
    pyrepr_value(&message, wrong);
    return pyaccess_raise(access, "InternalError", buffer_text(&message));
}

static void put_hashes(const struct building *building, const struct json_value *hashes)
{
    for (size_t i = 0; i < hashes->count; i++) {
        if (json_get(building->inputs, hashes->members[i].key) == NULL) {
            json_put(building->arena, building->inputs, hashes->members[i].key, hashes->members[i].value);
        }
    }
}

static bool assemble_documents_passed(const struct gate_documents *documents)
{
    for (size_t i = 0; i < documents->order->count; i++) {
        if (!text_is(documents->order->items[i], "assemble")) {
            continue;
        }
        const struct json_value *document = documents->items[i];
        return document != NULL && json_is_string(json_get_literal(document, "status"), "PASS");
    }
    return false;
}

static bool read_promises(struct pyaccess access, const struct json_value *assemble,
                          bool assemble_passed, struct json_value **promises)
{
    struct json_value *value = assemble == NULL ? NULL : json_get_literal(assemble, "promises");
    *promises = value == NULL ? json_new(access.arena, JSON_NULL) : value;
    if (value == NULL || value->kind == JSON_NULL) {
        return !assemble_passed ||
               pyaccess_raise(access, "InternalError", text_of("assemble metadata has no well-formed promises list"));
    }
    return promise_list_ok(value) ||
           pyaccess_raise(access, "InternalError", text_of("assemble metadata has no well-formed promises list"));
}

bool verdict_inputs_build(struct pyaccess access, const struct verdict_facts *facts, const struct gate_documents *documents,
                          struct json_value **inputs)
{
    const struct json_value *clone = verdict_metadata(documents, "clone");
    const struct json_value *assemble = verdict_metadata(documents, "assemble");
    struct json_value *promises = NULL;
    struct verdict_pins pins;
    if (!verdict_pins_read(access, facts->tree, json_get_literal(assemble, "manifest"), &pins) ||
        !read_promises(access, assemble, assemble_documents_passed(documents), &promises)) {
        return false;
    }
    struct building building = {access.arena, json_new(access.arena, JSON_OBJECT)};
    put(&building, "promise_files", promises);
    put_facts(&building, facts);
    put_commit(&building, clone, "head");
    put_commit(&building, clone, "base");
    put_commit(&building, clone, "merge_base");
    put(&building, "sim_seed_digest", json_get_literal(verdict_metadata(documents, "sim"), "seed_digest"));
    put_pins(&building, &pins);
    put(&building, "worker_image_sha256", worker_image(access.arena, assemble));
    put_hashes(&building, facts->hashes);
    *inputs = building.inputs;
    return refuse_incomplete(access, *inputs);
}
