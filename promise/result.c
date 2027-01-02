#include "result.h"
#include "limits.h"
#include "refusal.h"
#include "sources.h"
#include <stdio.h>
#include <string.h>
static const promise_source_t *g_sorted_sources[PROMISE_SOURCE_MAX];
static void write_json_string(FILE *out, const char *text)
{
    (void)fputc('"', out);
    for (size_t idx = 0U; text[idx] != '\0'; idx++) {
        unsigned char chr = (unsigned char)text[idx];
        if (chr == '"' || chr == '\\') {
            (void)fputc('\\', out);
            (void)fputc((int)chr, out);
        } else if (chr == '\n') {
            (void)fputs("\\n", out);
        } else if (chr == '\r') {
            (void)fputs("\\r", out);
        } else if (chr == '\t') {
            (void)fputs("\\t", out);
        } else if (chr < 0x20U) {
            (void)fprintf(out, "\\u%04x", (unsigned)chr);
        } else {
            (void)fputc((int)chr, out);
        }
    }
    (void)fputc('"', out);
}
static void write_fields(FILE *out, const promise_field_t *fields, uint32_t count)
{
    (void)fputc('{', out);
    for (uint32_t idx = 0U; idx < count; idx++) {
        if (idx > 0U) {
            (void)fputc(',', out);
        }
        write_json_string(out, fields[idx].name);
        (void)fputc(':', out);
        (void)fputs(fields[idx].json_value, out);
    }
    (void)fputc('}', out);
}
static void sort_sources(const promise_source_list_t *list)
{
    for (uint32_t idx = 0U; idx < list->count; idx++) {
        const promise_source_t *item = &list->items[idx];
        uint32_t pos = idx;
        while (pos > 0U && strcmp(g_sorted_sources[pos - 1U]->shown_path, item->shown_path) > 0) {
            g_sorted_sources[pos] = g_sorted_sources[pos - 1U];
            pos--;
        }
        g_sorted_sources[pos] = item;
    }
}
static void write_source_item(FILE *out, const promise_source_t *item, uint32_t index)
{
    if (index > 0U) {
        (void)fputc(',', out);
    }
    (void)fputs("{\"path\":", out);
    write_json_string(out, item->shown_path);
    (void)fputs(",\"preprocessed_sha256\":", out);
    write_json_string(out, item->digest);
    (void)fputc('}', out);
}
static void write_sources(FILE *out)
{
    const promise_source_list_t *list = promise_sources_active();
    sort_sources(list);
    (void)fputc('[', out);
    for (uint32_t idx = 0U; idx < list->count; idx++) {
        write_source_item(out, g_sorted_sources[idx], idx);
    }
    (void)fputc(']', out);
}
static void write_entry_failure(FILE *out, const promise_entry_t *entry)
{
    if (entry->verdict == PROMISE_VIOLATED) {
        (void)fputs("\"given\":", out);
        write_fields(out, entry->given, entry->given_count);
        (void)fputs(",\"got\":", out);
        write_fields(out, entry->got, entry->got_count);
        (void)fputs(",\"name\":", out);
        write_json_string(out, entry->name);
        (void)fputs(",\"property\":", out);
        write_json_string(out, entry->property);
    } else if (entry->verdict == PROMISE_BOUNDED) {
        (void)fputs("\"name\":", out);
        write_json_string(out, entry->name);
        (void)fputs(",\"property\":", out);
        write_json_string(out, entry->property);
    } else {
        (void)fputs("\"name\":", out);
        write_json_string(out, entry->name);
    }
}
static void write_promise_entry(FILE *out, const promise_entry_t *entry)
{
    (void)fputc('{', out);
    write_entry_failure(out, entry);
    (void)fprintf(out, ",\"verdict\":\"%s\"}", promise_verdict_name(entry->verdict));
}
static void write_head(FILE *out, const promise_output_t *output)
{
    (void)fputs("{\"bounds\":{\"arch\":", out);
    write_json_string(out, output->arch);
    (void)fprintf(out, ",\"unwind\":%u},\"limits\":{\"memory_bytes\":%lu,\"time_s\":%u},\"promises\":[", output->unwind,
                  (unsigned long)PROMISE_MEMORY_LIMIT_BYTES, PROMISE_TIME_LIMIT_S);
}
bool promise_write_refused(const promise_output_t *output)
{
    const promise_refusal_t *refusal = promise_refusal();
    FILE *out = fopen(output->path, "w");
    if (out == NULL) {
        return false;
    }
    write_head(out, output);
    (void)fputs("],\"refused\":{\"file\":", out);
    write_json_string(out, refusal->file);
    (void)fputs(",\"instead\":", out);
    write_json_string(out, refusal->instead);
    (void)fprintf(out, ",\"line\":%u,\"what\":", refusal->line);
    write_json_string(out, refusal->what);
    (void)fputs("},\"schema\":\"promise-proof/2\",\"sources\":", out);
    write_sources(out);
    (void)fputs(",\"verdict\":\"refused\"}\n", out);
    bool valid = ferror(out) == 0;
    return fclose(out) == 0 && valid;
}
bool promise_write_result(const promise_output_t *output, const promise_entry_t *entries, uint32_t count,
                          promise_verdict_t verdict)
{
    FILE *out = fopen(output->path, "w");
    if (out == NULL) {
        return false;
    }
    write_head(out, output);
    for (uint32_t idx = 0U; idx < count; idx++) {
        if (idx > 0U) {
            (void)fputc(',', out);
        }
        write_promise_entry(out, &entries[idx]);
    }
    (void)fputs("],\"schema\":\"promise-proof/2\",\"sources\":", out);
    write_sources(out);
    (void)fprintf(out, ",\"verdict\":\"%s\"}\n", promise_verdict_name(verdict));
    bool valid = ferror(out) == 0;
    return fclose(out) == 0 && valid;
}
static bool write_compare_head(FILE *out, const compare_entry_t *entry)
{
    (void)fputc('{', out);
    if (entry->failed[0] == '\0') {
        return false;
    }
    (void)fputs("\"failed\":", out);
    write_json_string(out, entry->failed);
    if (strcmp(entry->failed, "A") == 0 || strcmp(entry->failed, "B") == 0) {
        (void)fputs(",\"given\":", out);
        write_fields(out, entry->given, entry->given_count);
    }
    if (strcmp(entry->failed, "B") == 0) {
        (void)fputs(",\"got\":", out);
        write_fields(out, entry->got, entry->got_count);
    }
    return true;
}
static void write_compare_tail(FILE *out, const compare_entry_t *entry, bool had_failed)
{
    if (had_failed) {
        (void)fputc(',', out);
    }
    (void)fputs("\"name\":", out);
    write_json_string(out, entry->name);
    if (entry->property[0] != '\0') {
        (void)fputs(",\"property\":", out);
        write_json_string(out, entry->property);
    }
    if (entry->reason[0] != '\0') {
        (void)fputs(",\"reason\":", out);
        write_json_string(out, entry->reason);
    }
    if (entry->stronger != CMP_STRONGER_NONE) {
        const char *value = entry->stronger == CMP_STRONGER_TRUE
                                ? "true"
                                : (entry->stronger == CMP_STRONGER_FALSE ? "false" : "null");
        (void)fprintf(out, ",\"stronger\":%s", value);
    }
    (void)fprintf(out, ",\"verdict\":\"%s\"}", compare_verdict_name(entry->verdict));
}
static void write_compare_entry(FILE *out, const compare_entry_t *entry)
{
    bool had_failed = write_compare_head(out, entry);
    write_compare_tail(out, entry, had_failed);
}
static void read_compare_marker(FILE *out, const char *arch, const promise_compare_output_t *output)
{
    (void)fputs("{\"bounds\":{\"arch\":", out);
    write_json_string(out, arch);
    (void)fprintf(out, ",\"new_unwind\":%u,\"old_unwind\":%u},\"limits\":{\"memory_bytes\":%lu,\"time_s\":%u},\"promises\":[",
                  output->opts->new_unwind, output->opts->old_unwind, (unsigned long)PROMISE_MEMORY_LIMIT_BYTES,
                  PROMISE_TIME_LIMIT_S);
}
bool promise_write_compare_result(const promise_compare_output_t *output, const compare_entry_t *entries,
                                  uint32_t count, compare_verdict_t verdict)
{
    FILE *out = fopen(output->path, "w");
    if (out == NULL) {
        return false;
    }
    read_compare_marker(out, output->opts->arch, output);
    for (uint32_t idx = 0U; idx < count; idx++) {
        if (idx > 0U) {
            (void)fputc(',', out);
        }
        write_compare_entry(out, &entries[idx]);
    }
    (void)fprintf(out, "],\"schema\":\"promise-compare/1\",\"verdict\":\"%s\"}\n", compare_verdict_name(verdict));
    bool valid = ferror(out) == 0;
    return fclose(out) == 0 && valid;
}
