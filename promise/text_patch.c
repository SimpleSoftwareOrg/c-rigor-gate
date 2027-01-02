#include "text_patch.h"

#include "guard.h"
#include "limits.h"
#include "sources.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>

enum { CHANGES_MAX = 1U << 17 };

typedef struct {
    char *text;
    size_t length;
    size_t capacity;
    bool full;
} writer_t;

/* `pair = (struct pair){pair.second, pair.first}`: C builds the value first, the prover stores member by member.
 * With `*&` before the literal the prover builds a temporary object, and the meaning in C is the same. */
static const char g_temporary[] = "*&";
static text_change_t g_changes[CHANGES_MAX];
static uint32_t g_change_count;
static char g_copy[PROMISE_INPUT_LIMIT_BYTES];
static char g_original[PROMISE_INPUT_LIMIT_BYTES];
static char g_paths[PROMISE_UNITS_MAX][PROMISE_PATH_MAX];
static uint32_t g_path_count;

void text_patch_reset(void)
{
    g_change_count = 0U;
}

static bool goes_before(const text_change_t *left, const text_change_t *right)
{
    return left->unit < right->unit || (left->unit == right->unit && left->offset < right->offset);
}

static bool put_change(const text_change_t *change, uint32_t slot, const char **error)
{
    if (g_change_count >= (uint32_t)CHANGES_MAX) {
        *error = "too many places of the text need a change for the prover";
        return false;
    }
    memmove(&g_changes[slot + 1U], &g_changes[slot], (size_t)(g_change_count - slot) * sizeof g_changes[0]);
    g_changes[slot] = *change;
    g_change_count++;
    return true;
}

bool text_patch_open(const text_change_t *change, const char **error)
{
    uint32_t slot = g_change_count;
    while (slot > 0U && goes_before(change, &g_changes[slot - 1U])) {
        slot--;
    }
    return put_change(change, slot, error);
}

bool text_patch_close(const text_change_t *change, const char **error)
{
    uint32_t slot = g_change_count;
    while (slot > 0U && !goes_before(&g_changes[slot - 1U], change)) {
        slot--;
    }
    return put_change(change, slot, error);
}

bool text_patch_temporary(uint32_t unit, uint32_t offset, const char **error)
{
    for (uint32_t idx = 0U; idx < g_change_count; idx++) {
        if (g_changes[idx].unit == unit && g_changes[idx].offset == offset && g_changes[idx].before == g_temporary) {
            return true;
        }
    }
    text_change_t change = {unit, offset, g_temporary, "", 0U, 0U, 0U, false};
    return text_patch_open(&change, error);
}

void text_patch_drop(uint32_t unit, uint32_t from, uint32_t end)
{
    uint32_t kept = 0U;
    for (uint32_t idx = 0U; idx < g_change_count; idx++) {
        const text_change_t *change = &g_changes[idx];
        if (change->unit != unit || change->offset < from || change->offset >= end) {
            g_changes[kept++] = *change;
        }
    }
    g_change_count = kept;
}

static size_t added_bytes(const text_change_t *change)
{
    return strlen(change->before) + strlen(change->after) + (size_t)(change->copy_end - change->copy_from) + (change->keeps_sign ? 1U : 0U);
}

size_t text_patch_moved(uint32_t unit, size_t offset)
{
    size_t added = 0U;
    size_t taken = 0U;
    for (uint32_t idx = 0U; idx < g_change_count; idx++) {
        if (g_changes[idx].unit == unit && (size_t)g_changes[idx].offset <= offset) {
            added += added_bytes(&g_changes[idx]);
            taken += g_changes[idx].takes;
        }
    }
    return offset + added - taken;
}

bool text_patch_needed(uint32_t unit)
{
    for (uint32_t idx = 0U; idx < g_change_count; idx++) {
        if (g_changes[idx].unit == unit) {
            return true;
        }
    }
    return false;
}

bool text_patch_between(uint32_t unit, uint32_t begin, uint32_t end)
{
    for (uint32_t idx = 0U; idx < g_change_count; idx++) {
        const text_change_t *change = &g_changes[idx];
        if (change->unit == unit && change->offset >= begin && change->offset <= end) {
            return true;
        }
    }
    return false;
}

static void write_bytes(writer_t *writer, const char *bytes, size_t length)
{
    if (writer->length + length > writer->capacity) {
        writer->full = true;
        return;
    }
    memcpy(writer->text + writer->length, bytes, length);
    writer->length += length;
}

/* The operator between two parts of an expression; only blanks and marks of lines may stand before it. */
static size_t find_operator(const char *text, size_t length, size_t pos, uint32_t signs)
{
    bool line_begins = false;
    while (pos < length) {
        if (line_begins && text[pos] == '#') {
            while (pos < length && text[pos] != '\n') {
                pos++;
            }
        } else if (text[pos] == '\n') {
            line_begins = true;
            pos++;
        } else if (text[pos] == ' ' || text[pos] == '\t') {
            pos++;
        } else {
            break;
        }
    }
    if (pos + 1U >= length || text[pos] == '\0') {
        return SIZE_MAX;
    }
    bool pair = text[pos + 1U] == '=' && strchr("=!+-*/", text[pos]) != NULL;
    bool one = strchr("=-[]", text[pos]) != NULL && !pair;
    return (signs == 1U ? one : pair) ? pos : SIZE_MAX;
}

static bool write_change(writer_t *writer, const text_change_t *change, size_t length, size_t *pos)
{
    char sign = ' ';
    if (change->takes != 0U) {
        size_t place = find_operator(g_original, length, *pos, change->takes);
        if (place == SIZE_MAX) {
            return false;
        }
        write_bytes(writer, g_original + *pos, place - *pos);
        sign = g_original[place];
        *pos = place + change->takes;
    }
    write_bytes(writer, change->before, strlen(change->before));
    if (change->keeps_sign) {
        write_bytes(writer, &sign, 1U);
    }
    if (change->copy_end > change->copy_from) {
        write_bytes(writer, g_original + change->copy_from, change->copy_end - change->copy_from);
    }
    write_bytes(writer, change->after, strlen(change->after));
    return true;
}

bool text_patch_apply(uint32_t unit, char *text, size_t *length, size_t capacity, const char **error)
{
    writer_t writer = {text, 0U, capacity, false};
    size_t pos = 0U;
    memcpy(g_original, text, *length);
    for (uint32_t idx = 0U; idx < g_change_count; idx++) {
        const text_change_t *change = &g_changes[idx];
        if (change->unit != unit) {
            continue;
        }
        bool valid = change->offset >= pos && change->offset <= *length && change->copy_end <= *length;
        if (valid) {
            write_bytes(&writer, g_original + pos, change->offset - pos);
            pos = change->offset;
            valid = write_change(&writer, change, *length, &pos);
        }
        if (!valid) {
            *error = "cannot find a place of the syntax tree again in the text";
            return false;
        }
    }
    write_bytes(&writer, g_original + pos, *length - pos);
    if (writer.full) {
        *error = "the text for the prover exceeds the limit";
        return false;
    }
    *length = writer.length;
    return true;
}

static bool read_copy(const char *path, size_t *length)
{
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return false;
    }
    *length = fread(g_copy, 1U, sizeof g_copy, file);
    bool valid = ferror(file) == 0 && fgetc(file) == EOF;
    return fclose(file) == 0 && valid;
}

bool text_patch_file(uint32_t unit, const char **path, const char **error)
{
    size_t length = 0U;
    if (!text_patch_needed(unit)) {
        return true;
    }
    if (g_path_count >= PROMISE_UNITS_MAX || !read_copy(*path, &length)) {
        *error = "cannot read a source again";
        return false;
    }
    if (!text_patch_apply(unit, g_copy, &length, sizeof g_copy, error) ||
        !promise_write_temp_file(g_copy, length, g_paths[g_path_count], error)) {
        return false;
    }
    *path = g_paths[g_path_count++];
    return true;
}

bool text_patch_sources(uint32_t first_unit, const char **error)
{
    promise_source_list_t *list = promise_sources_active();
    for (uint32_t idx = 0U; idx < list->count; idx++) {
        if (!text_patch_file(first_unit + idx, &list->items[idx].file_path, error)) {
            return false;
        }
    }
    return true;
}

void text_patch_cleanup(void)
{
    while (g_path_count > 0U) {
        (void)unlink(g_paths[--g_path_count]);
    }
}
