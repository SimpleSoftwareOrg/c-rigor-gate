#include "structure_shared.h"

#include "buffer.h"

static const char *const file_keys[] = {"path", "lines", "bytes", "longest_line"};
static const char *const unit_keys[] = {"src", "files", "functions", "refs"};
static const char *const unit_optional_keys[] = {"conversions", "pointer_casts", "int_casts", "unions", "names", "declared_types",
                                                 "gate_files", "callback_slots", "catalogs", "catalog_casts", "magic_literals"};

static bool parse_file(const struct facts_reader *reader, const struct json_value *entry, struct structure_file *file)
{
    struct name_list keys = {file_keys, 4};
    return structure_exact(reader, entry, keys, "file") &&
           structure_text(reader, json_get_literal(entry, "path"), "file path", &file->path) &&
           facts_natural(reader, json_get_literal(entry, "lines"), "lines", &file->lines) &&
           facts_natural(reader, json_get_literal(entry, "bytes"), "bytes", &file->bytes) &&
           facts_natural(reader, json_get_literal(entry, "longest_line"), "longest_line", &file->longest_line);
}

static bool distinct_paths(struct arena *arena, const struct structure_unit *unit)
{
    struct text *paths = arena_allocate(arena, (unit->file_count + 1) * sizeof *paths);
    for (size_t i = 0; i < unit->file_count; i++) {
        paths[i] = unit->files[i].path;
    }
    struct text_set set;
    return text_set_build(arena, paths, unit->file_count, &set);
}

static bool parse_files(const struct facts_reader *reader, const struct json_value *files, struct structure_unit *unit)
{
    unit->file_count = 0;
    if (!structure_list(reader, files, "files")) {
        return false;
    }
    unit->files = arena_allocate(reader->arena, (files->count + 1) * sizeof *unit->files);
    for (size_t i = 0; i < files->count; i++) {
        if (!parse_file(reader, files->items[i], &unit->files[i])) {
            return false;
        }
        unit->file_count++;
    }
    return distinct_paths(reader->arena, unit) || facts_fail(reader, "a file listed twice in a unit");
}

static bool lists_source(const struct structure_unit *unit)
{
    for (size_t i = 0; i < unit->file_count; i++) {
        if (text_equal(unit->files[i].path, unit->src)) {
            return true;
        }
    }
    return false;
}

static bool unit_source(const struct facts_reader *reader, const struct json_value *entry, struct structure_unit *unit)
{
    if (!structure_text(reader, json_get_literal(entry, "src"), "unit src", &unit->src)) {
        return false;
    }
    unit->generated = json_get_literal(entry, "generated") != NULL && json_get_literal(entry, "generated")->kind == JSON_TRUE;
    if (unit->generated || lists_source(unit)) {
        return true;
    }
    struct buffer message;
    buffer_start(&message, reader->arena);
    buffer_add_string(&message, "unit ");
    buffer_add_text(&message, unit->src);
    buffer_add_string(&message, " does not list its own source among its files");
    return facts_fail_text(reader, buffer_text(&message));
}

static bool parse_functions(const struct facts_reader *reader, const struct json_value *functions, struct structure_unit *unit)
{
    unit->function_count = 0;
    if (!structure_list(reader, functions, "functions")) {
        return false;
    }
    unit->functions = arena_allocate(reader->arena, (functions->count + 1) * sizeof *unit->functions);
    for (size_t i = 0; i < functions->count; i++) {
        if (!structure_parse_function(reader, functions->items[i], &unit->functions[i])) {
            return false;
        }
        unit->function_count++;
    }
    return true;
}

struct text_list_spec {
    const char *list;
    const char *item;
    struct text **items;
    size_t *count;
};

static bool text_list(const struct facts_reader *reader, const struct json_value *value, const struct text_list_spec *spec)
{
    *spec->count = 0;
    if (value == NULL || value->kind == JSON_NULL) {
        return true;
    }
    if (!structure_list(reader, value, spec->list)) {
        return false;
    }
    *spec->items = arena_allocate(reader->arena, (value->count + 1) * sizeof **spec->items);
    for (size_t i = 0; i < value->count; i++) {
        if (!structure_text(reader, value->items[i], spec->item, &(*spec->items)[i])) {
            return false;
        }
        *spec->count += 1;
    }
    return true;
}

bool structure_names(const struct facts_reader *reader, const struct json_value *value, const char *what, struct structure_names *names)
{
    struct text_list_spec spec = {what, what, &names->items, &names->count};
    names->items = NULL;
    return text_list(reader, value, &spec);
}

static bool gate_files(const struct facts_reader *reader, const struct json_value *value, struct structure_unit *unit)
{
    struct text_list_spec spec = {"gate_files", "gate file", &unit->gate_files, &unit->gate_file_count};
    return text_list(reader, value, &spec);
}

static bool callback_slots(const struct facts_reader *reader, const struct json_value *value, struct structure_unit *unit)
{
    struct text_list_spec spec = {"callback_slots", "callback slot", &unit->callback_slots, &unit->callback_slot_count};
    return text_list(reader, value, &spec);
}

static bool unit_text_lists(const struct facts_reader *reader, const struct json_value *entry, struct structure_unit *unit)
{
    return gate_files(reader, json_get_literal(entry, "gate_files"), unit) &&
           callback_slots(reader, json_get_literal(entry, "callback_slots"), unit) &&
           structure_names(reader, json_get_literal(entry, "opened_records"), "opened_records", &unit->opened_records) &&
           structure_names(reader, json_get_literal(entry, "held_records"), "held_records", &unit->held_records) &&
           structure_names(reader, json_get_literal(entry, "called_outside"), "called_outside", &unit->called_outside);
}

static bool event_facts(const struct facts_reader *reader, const struct structure_entry *source, struct structure_unit *unit)
{
    const struct json_value *entry = source->value;
    return structure_records(reader, json_get_literal(entry, "catalogs"), "catalogs", &unit->catalogs) &&
           structure_records(reader, json_get_literal(entry, "catalog_casts"), "catalog_casts", &unit->catalog_casts) &&
           structure_records(reader, json_get_literal(entry, "contract_uses"), "contract_uses", &unit->contract_uses) &&
           structure_shared_records(reader, source, "linked", &unit->linked);
}

static bool result_facts(const struct facts_reader *reader, const struct structure_entry *source, struct structure_unit *unit)
{
    const struct json_value *entry = source->value;
    return structure_records(reader, json_get_literal(entry, "unmarked_results"), "unmarked_results", &unit->unmarked_results) &&
           structure_records(reader, json_get_literal(entry, "discarded_results"), "discarded_results", &unit->discarded_results) &&
           structure_records(reader, json_get_literal(entry, "return_conventions"), "return_conventions", &unit->return_conventions) &&
           structure_records(reader, json_get_literal(entry, "page_totals"), "page_totals", &unit->page_totals) &&
           structure_shared_records(reader, source, "house_facts", &unit->house_facts);
}

static bool unit_facts(const struct facts_reader *reader, const struct structure_entry *source, struct structure_unit *unit)
{
    const struct json_value *entry = source->value;
    return structure_conversions(reader, json_get_literal(entry, "conversions"), &unit->conversions) &&
           structure_records(reader, json_get_literal(entry, "pointer_casts"), "pointer_casts", &unit->pointer_casts) &&
           structure_records(reader, json_get_literal(entry, "unions"), "unions", &unit->unions) &&
           structure_shared_records(reader, source, "names", &unit->names) &&
           structure_shared_records(reader, source, "declared_types", &unit->declared_types) &&
           unit_text_lists(reader, entry, unit) &&
           structure_records(reader, json_get_literal(entry, "int_casts"), "int_casts", &unit->int_casts) &&
           structure_records(reader, json_get_literal(entry, "magic_literals"), "magic_literals", &unit->magic_literals) &&
           event_facts(reader, source, unit) && result_facts(reader, source, unit);
}

static bool unit_house_rules(const struct facts_reader *reader, const struct structure_entry *source, struct structure_unit *unit)
{
    const struct json_value *entry = source->value;
    const struct json_value *mark = json_get_literal(entry, "house_rules");
    bool has_house = mark != NULL || json_get_literal(entry, "house_facts") != NULL;
    if (source->shared->given && !source->shared->is_house && has_house) {
        return facts_fail(reader, "house rules require schema 4");
    }
    if (mark == NULL) {
        unit->house_rules = false;
        return true;
    }
    unit->house_rules = mark->kind == JSON_TRUE;
    return mark->kind == JSON_TRUE || mark->kind == JSON_FALSE || facts_fail(reader, "unit house_rules must be true or false");
}

static const char *const newer_keys[] = {"unmarked_results", "discarded_results", "return_conventions", "page_totals", "contract_uses",
                                         "house_facts", "house_rules", "linked", "generated", "opened_records", "held_records", "called_outside"};

bool structure_parse_unit(const struct facts_reader *reader, const struct structure_entry *source, struct structure_unit *unit)
{
    const struct json_value *entry = source->value;
    struct key_spec spec = {{unit_keys, 4}, {unit_optional_keys, 11}, "unit"};
    struct name_list newer = {newer_keys, sizeof newer_keys / sizeof newer_keys[0]};
    return structure_optional(reader, structure_without(reader->arena, entry, newer), &spec) && unit_house_rules(reader, source, unit) &&
           parse_files(reader, json_get_literal(entry, "files"), unit) && unit_source(reader, entry, unit) &&
           parse_functions(reader, json_get_literal(entry, "functions"), unit) &&
           structure_sites(reader, json_get_literal(entry, "refs"), true, &unit->refs) && unit_facts(reader, source, unit);
}
