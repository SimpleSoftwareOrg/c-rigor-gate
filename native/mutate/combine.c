#include "combine.h"

#include "collect_part.h"
#include "json_files.h"
#include "report.h"
#include "tool_error.h"

#include <stdlib.h>

enum { OUT_OPTION, PART_OPTION };

static const struct option_spec combine_specs[] = {{"--out", OPTION_VALUE, 1, true}, {"PART", OPTION_WORDS, 1, true}};
static const struct option_parser combine_parser = {"tool.py", "usage: tool.py [-h] --out OUT PART [PART ...]\n", combine_specs, 2};

struct part_file {
    const char *path;
    struct json_value *report;
    struct json_value *part;
    long long index;
    long long total;
};

struct combining {
    struct work work;
    struct part_file *parts;
    size_t count;
    struct json_value *plan;
    struct json_value *owners;
    struct json_value *runs;
};

static struct text number_text(struct arena *arena, long long number)
{
    struct buffer digits;
    buffer_start(&digits, arena);
    buffer_add_signed(&digits, number);
    return buffer_text(&digits);
}

static bool refuse(struct work work, const struct text *pieces, size_t count)
{
    struct buffer message;
    buffer_start(&message, work.arena);
    buffer_add_string(&message, "tool.py: combine: ");
    for (size_t i = 0; i < count; i++) {
        buffer_add_text(&message, pieces[i]);
    }
    return tool_exit(work, &message);
}

static bool read_part(struct work work, struct part_file *file)
{
    if (!json_file_read(work, file->path, &file->report)) {
        return false;
    }
    file->part = json_get_literal(file->report, "part");
    if (!collect_part_valid(file->part)) {
        const struct text pieces[] = {text_of(file->path), text_of(" is not a partial report (part K of N, 1 <= K <= N, with the ids to_run and ran)")};
        return refuse(work, pieces, sizeof pieces / sizeof pieces[0]);
    }
    file->index = json_get_literal(file->part, "index")->integer;
    file->total = json_get_literal(file->part, "count")->integer;
    return true;
}

static bool same_total(struct work work, const struct part_file *first, const struct part_file *file)
{
    if (file->total == first->total) {
        return true;
    }
    const struct text pieces[] = {text_of("the parts disagree on their count: "), text_of(first->path), text_of(" says "),
                                  number_text(work.arena, first->total),      text_of(", "),         text_of(file->path),
                                  text_of(" says "),                          number_text(work.arena, file->total)};
    return refuse(work, pieces, sizeof pieces / sizeof pieces[0]);
}

static bool read_parts(const struct combining *combining)
{
    for (size_t i = 0; i < combining->count; i++) {
        if (!read_part(combining->work, &combining->parts[i]) || !same_total(combining->work, &combining->parts[0], &combining->parts[i])) {
            return false;
        }
    }
    return true;
}

static const struct part_file *part_at(const struct combining *combining, long long position, size_t before)
{
    for (size_t i = 0; i < before; i++) {
        if (combining->parts[i].index == position) {
            return &combining->parts[i];
        }
    }
    return NULL;
}

static int compare_parts(const void *left, const void *right)
{
    const struct part_file *first = left;
    const struct part_file *second = right;
    return (first->index > second->index) - (first->index < second->index);
}

static bool check_twice(const struct combining *combining)
{
    struct work work = combining->work;
    for (size_t i = 0; i < combining->count; i++) {
        if (part_at(combining, combining->parts[i].index, i) != NULL) {
            const struct text pieces[] = {text_of("part "), number_text(work.arena, combining->parts[i].index), text_of(" is given twice")};
            return refuse(work, pieces, sizeof pieces / sizeof pieces[0]);
        }
    }
    return true;
}

static bool check_missing(const struct combining *combining)
{
    struct work work = combining->work;
    long long total = combining->parts[0].total;
    for (long long position = 1; position <= total && position <= (long long)combining->count + 1; position++) {
        if (part_at(combining, position, combining->count) == NULL) {
            const struct text pieces[] = {text_of("part "), number_text(work.arena, position), text_of(" of "), number_text(work.arena, total),
                                          text_of(" is missing")};
            return refuse(work, pieces, sizeof pieces / sizeof pieces[0]);
        }
    }
    return true;
}

static struct json_value *with_runs(struct arena *arena, const struct json_value *mutant, struct json_value *runs)
{
    static const char *const dropped[] = {"runs"};
    struct json_value *copy = json_copy_without(arena, mutant, dropped, sizeof dropped / sizeof dropped[0]);
    json_put_literal(arena, copy, "runs", runs);
    return copy;
}

static struct json_value *blank_ran(struct arena *arena, struct json_value *mutants, const struct json_value *ran)
{
    if (mutants->kind != JSON_ARRAY) {
        return mutants;
    }
    struct json_value *blank = json_new(arena, JSON_ARRAY);
    for (size_t i = 0; i < mutants->count; i++) {
        struct json_value *mutant = mutants->items[i];
        json_append(arena, blank, collect_part_ran(ran, mutant) ? with_runs(arena, mutant, json_new(arena, JSON_OBJECT)) : mutant);
    }
    return blank;
}

static struct json_value *common_of(struct arena *arena, const struct part_file *file)
{
    static const char *const replaced[] = {"mutants", "part"};
    static const char *const dropped[] = {"index", "ran"};
    struct json_value *common = json_copy_without(arena, file->report, replaced, sizeof replaced / sizeof replaced[0]);
    struct json_value *mutants = json_get_literal(file->report, "mutants");
    const struct json_value *ran = collect_part_ids(arena, json_get_literal(file->part, "ran"));
    json_put_literal(arena, common, "part", json_copy_without(arena, file->part, dropped, sizeof dropped / sizeof dropped[0]));
    if (mutants != NULL) {
        json_put_literal(arena, common, "mutants", blank_ran(arena, mutants, ran));
    }
    return common;
}

static bool agree(struct work work, const struct part_file *first, const struct part_file *file)
{
    struct text expected;
    struct text found;
    if (!json_file_bytes(work, common_of(work.arena, first), &expected) || !json_file_bytes(work, common_of(work.arena, file), &found)) {
        return false;
    }
    if (text_equal(expected, found)) {
        return true;
    }
    const struct text pieces[] = {text_of("parts "), number_text(work.arena, first->index), text_of(" and "), number_text(work.arena, file->index),
                                  text_of(" disagree on more than their runs")};
    return refuse(work, pieces, sizeof pieces / sizeof pieces[0]);
}

static bool check_agree(const struct combining *combining)
{
    for (size_t i = 1; i < combining->count; i++) {
        if (!agree(combining->work, &combining->parts[0], &combining->parts[i])) {
            return false;
        }
    }
    return true;
}

static bool claim(const struct combining *combining, const struct part_file *file, struct text identity)
{
    struct work work = combining->work;
    const struct json_value *owner = json_get(combining->owners, identity);
    if (json_get(combining->plan, identity) == NULL) {
        const struct text pieces[] = {text_of("part "), number_text(work.arena, file->index), text_of(" ran mutant "), identity,
                                      text_of(", which is not to be run")};
        return refuse(work, pieces, sizeof pieces / sizeof pieces[0]);
    }
    if (owner != NULL) {
        const struct text pieces[] = {text_of("the runs of mutant "), identity, text_of(" are in parts "), number_text(work.arena, owner->integer),
                                      text_of(" and "), number_text(work.arena, file->index)};
        return refuse(work, pieces, sizeof pieces / sizeof pieces[0]);
    }
    json_put(work.arena, combining->owners, identity, json_integer(work.arena, file->index));
    return true;
}

static void keep_runs(const struct combining *combining, const struct part_file *file)
{
    struct arena *arena = combining->work.arena;
    const struct json_value *ran = collect_part_ids(arena, json_get_literal(file->part, "ran"));
    const struct json_value *mutants = json_get_literal(file->report, "mutants");
    for (size_t i = 0; mutants != NULL && mutants->kind == JSON_ARRAY && i < mutants->count; i++) {
        struct json_value *runs = json_get_literal(mutants->items[i], "runs");
        if (collect_part_ran(ran, mutants->items[i])) {
            json_set(arena, combining->runs, json_get_literal(mutants->items[i], "id")->string, runs != NULL ? runs : json_new(arena, JSON_OBJECT));
        }
    }
}

static bool claim_part(const struct combining *combining, const struct part_file *file)
{
    const struct json_value *ran = json_get_literal(file->part, "ran");
    for (size_t i = 0; i < ran->count; i++) {
        if (!claim(combining, file, ran->items[i]->string)) {
            return false;
        }
    }
    keep_runs(combining, file);
    return true;
}

static bool claim_parts(const struct combining *combining)
{
    for (size_t i = 0; i < combining->count; i++) {
        if (!claim_part(combining, &combining->parts[i])) {
            return false;
        }
    }
    return true;
}

static bool check_all_ran(const struct combining *combining)
{
    struct work work = combining->work;
    const struct json_value *to_run = json_get_literal(combining->parts[0].part, "to_run");
    for (size_t i = 0; i < to_run->count; i++) {
        if (json_get(combining->owners, to_run->items[i]->string) == NULL) {
            const struct text pieces[] = {text_of("mutant "), to_run->items[i]->string, text_of(" is to be run but no part ran it")};
            return refuse(work, pieces, sizeof pieces / sizeof pieces[0]);
        }
    }
    return true;
}

static struct json_value *filled(const struct combining *combining, struct json_value *mutants)
{
    struct arena *arena = combining->work.arena;
    if (mutants->kind != JSON_ARRAY) {
        return mutants;
    }
    struct json_value *full = json_new(arena, JSON_ARRAY);
    for (size_t i = 0; i < mutants->count; i++) {
        const struct json_value *identity = json_get_literal(mutants->items[i], "id");
        struct json_value *runs = identity != NULL && identity->kind == JSON_STRING ? json_get(combining->runs, identity->string) : NULL;
        json_append(arena, full, runs != NULL ? with_runs(arena, mutants->items[i], runs) : mutants->items[i]);
    }
    return full;
}

static struct json_value *combined(const struct combining *combining)
{
    static const char *const dropped[] = {"mutants", "part"};
    struct arena *arena = combining->work.arena;
    const struct part_file *first = &combining->parts[0];
    struct json_value *report = json_copy_without(arena, first->report, dropped, sizeof dropped / sizeof dropped[0]);
    struct json_value *mutants = json_get_literal(first->report, "mutants");
    if (mutants != NULL) {
        json_put_literal(arena, report, "mutants", filled(combining, mutants));
    }
    return report;
}

static bool combine_parts(struct combining *combining, const char *out)
{
    struct arena *arena = combining->work.arena;
    if (!read_parts(combining) || !check_twice(combining) || !check_missing(combining)) {
        return false;
    }
    qsort(combining->parts, combining->count, sizeof *combining->parts, compare_parts);
    if (!check_agree(combining)) {
        return false;
    }
    combining->plan = collect_part_ids(arena, json_get_literal(combining->parts[0].part, "to_run"));
    combining->owners = json_new(arena, JSON_OBJECT);
    combining->runs = json_new(arena, JSON_OBJECT);
    return claim_parts(combining) && check_all_ran(combining) && json_file_write(combining->work, out, combined(combining));
}

static void gather(struct combining *combining, const struct options *options)
{
    combining->parts = arena_allocate(combining->work.arena, (options_uses(options, PART_OPTION) + 1) * sizeof *combining->parts);
    for (size_t i = 0; i < options->count; i++) {
        if (options->uses[i].option == PART_OPTION) {
            combining->parts[combining->count] = (struct part_file){.path = options->uses[i].values[0]};
            combining->count++;
        }
    }
}

int combine_run(struct work work, struct arguments arguments, const struct list *command)
{
    (void)command;
    struct options options = {.arena = work.arena};
    enum options_outcome outcome = options_parse(&combine_parser, arguments, &options);
    if (outcome != OPTIONS_PARSED) {
        return outcome == OPTIONS_HELP ? TOOL_DONE : TOOL_USAGE;
    }
    struct combining combining = {.work = work};
    gather(&combining, &options);
    combine_parts(&combining, options_last(&options, OUT_OPTION));
    return tool_error_report(work.arena, work.failure);
}
