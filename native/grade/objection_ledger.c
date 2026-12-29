#define _POSIX_C_SOURCE 200809L

#include "objection_ledger.h"

#include "file_io.h"
#include "json_read.h"
#include "json_write.h"
#include "pycheck.h"
#include "realpath.h"

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

static const char *const row_keys[] = {"answer", "caller", "function", "head", "input", "path", "refused", "task", "witness"};
static const char *const row_names[] = {"witness", "task", "head", "caller", "path", "function", "input", "answer"};

struct ledger_line {
    struct text bytes;
    size_t start;
    size_t end;
};

static bool inside(const struct grading *grading, const char *path, const char *root)
{
    struct text resolved_path;
    struct text resolved_root;
    if (!python_realpath(grading->arena, text_of(path), &resolved_path, grading->failure) ||
        !python_realpath(grading->arena, text_of(root), &resolved_root, grading->failure)) {
        return true;
    }
    if (text_equal(resolved_path, resolved_root)) {
        return true;
    }
    return text_starts_with(resolved_path, resolved_root) && resolved_path.length > resolved_root.length &&
           (resolved_root.bytes[resolved_root.length - 1] == '/' ||
            resolved_path.bytes[resolved_root.length] == '/');
}

static bool place_okay(const struct grading *grading, const struct objection_places *places)
{
    bool outside = !inside(grading, places->ledger, places->repository) && !inside(grading, places->ledger, places->work) &&
                   !inside(grading, places->ledger, places->witness);
    return outside || grading_refuse(grading, "the ledger lies in the product, work or witness tree: ", text_of(places->ledger));
}

static bool lock_opened(const struct grading *grading, struct text path, int opened, int *descriptor)
{
    int lock_error = 0;
    while (flock(opened, LOCK_EX) != 0) {
        if (errno != EINTR) {
            lock_error = errno;
            break;
        }
    }
    struct stat status;
    if (lock_error == 0 && fstat(opened, &status) == 0 && S_ISREG(status.st_mode)) {
        *descriptor = opened;
        return true;
    }
    close(opened);
    return lock_error != 0 ? grading_refuse(grading, "cannot lock the ledger: ", path)
                           : grading_refuse(grading, "the ledger is not a regular file: ", path);
}

static bool open_locked(const struct grading *grading, const char *path, int *descriptor)
{
    struct stat status;
    if (lstat(path, &status) == 0 && (!S_ISREG(status.st_mode) || S_ISLNK(status.st_mode))) {
        return grading_refuse(grading, "the ledger is a link or not a regular file: ", text_of(path));
    }
    int opened = open(path, O_RDWR | O_CREAT | O_APPEND | O_NOFOLLOW | O_CLOEXEC, 0644);
    if (opened < 0) {
        return grading_refuse(grading, "cannot open the ledger: ", text_of(path));
    }
    return lock_opened(grading, text_of(path), opened, descriptor);
}

static bool answer_known(struct text word)
{
    static const char *const words[] = {"confirmed", "not-confirmed", "outside", "bad-objection", "error"};
    for (size_t i = 0; i < sizeof words / sizeof words[0]; i++) {
        if (text_is(word, words[i])) {
            return true;
        }
    }
    return false;
}

static bool string_fields(const struct grading *grading, const struct json_value *value, struct objection_row *row)
{
    struct text *fields[] = {&row->witness, &row->task, &row->head, &row->caller,
                             &row->path, &row->function, &row->input, &row->answer};
    for (size_t i = 0; i < sizeof row_names / sizeof row_names[0]; i++) {
        const struct json_value *field = json_get_literal(value, row_names[i]);
        if (field->kind != JSON_STRING) {
            return grading_refuse(grading, "a damaged ledger line", text_of(""));
        }
        *fields[i] = field->string;
    }
    return true;
}

static bool read_refused(const struct grading *grading, const struct json_value *value, struct objection_row *row)
{
    const struct json_value *refused = json_get_literal(value, "refused");
    if (refused->kind != JSON_TRUE && refused->kind != JSON_FALSE) {
        return grading_refuse(grading, "a damaged ledger line", text_of(""));
    }
    row->refused = refused->kind == JSON_TRUE;
    return answer_known(row->answer) || grading_refuse(grading, "a damaged ledger line", text_of(""));
}

static bool read_line(const struct grading *grading, struct text line, struct objection_row *row)
{
    struct json_value *value = NULL;
    struct failure problem;
    failure_clear(&problem);
    if (!json_parse(grading->arena, line, &value, &problem) || value->kind != JSON_OBJECT) {
        return grading_refuse(grading, "a damaged ledger line", text_of(""));
    }
    struct name_list keys = {(const char *const *)row_keys, sizeof row_keys / sizeof row_keys[0]};
    if (!pycheck_exact_keys(value, keys)) {
        return grading_refuse(grading, "a damaged ledger line", text_of(""));
    }
    return string_fields(grading, value, row) && read_refused(grading, value, row);
}

static bool append_row(const struct grading *grading, struct objection_ledger *ledger, struct objection_row row)
{
    if (ledger->count == ledger->capacity) {
        size_t capacity = ledger->capacity * 2 + 8;
        struct objection_row *rows = arena_allocate(grading->arena, capacity * sizeof *rows);
        for (size_t i = 0; i < ledger->count; i++) {
            rows[i] = ledger->rows[i];
        }
        ledger->rows = rows;
        ledger->capacity = capacity;
    }
    ledger->rows[ledger->count++] = row;
    return true;
}

static bool add_line(const struct grading *grading, struct objection_ledger *ledger, const struct ledger_line *line)
{
    if (line->end == line->start) {
        return grading_refuse(grading, "a damaged ledger line", text_of(""));
    }
    struct objection_row row;
    memset(&row, 0, sizeof row);
    struct text bytes = {line->bytes.bytes + line->start, line->end - line->start};
    return read_line(grading, bytes, &row) && append_row(grading, ledger, row);
}

static bool off_t_read(const struct grading *grading, struct objection_ledger *ledger, struct text *bytes)
{
    if (lseek(ledger->descriptor, 0, SEEK_SET) < 0 || !file_read_descriptor(grading->arena, ledger->descriptor, bytes)) {
        return grading_refuse(grading, "cannot read the ledger", text_of(""));
    }
    return true;
}

static bool read_rows(const struct grading *grading, struct objection_ledger *ledger)
{
    struct text bytes;
    if (!off_t_read(grading, ledger, &bytes)) {
        return false;
    }
    size_t start = 0;
    while (start < bytes.length) {
        size_t end = start;
        while (end < bytes.length && bytes.bytes[end] != '\n') {
            end++;
        }
        if (end == bytes.length) {
            return grading_refuse(grading, "a damaged ledger line", text_of(""));
        }
        struct ledger_line line = {bytes, start, end};
        if (!add_line(grading, ledger, &line)) {
            return false;
        }
        start = end + 1;
    }
    return true;
}

bool objection_ledger_open(const struct grading *grading, const struct objection_places *places, struct objection_ledger *ledger)
{
    *ledger = (struct objection_ledger){.descriptor = -1};
    return place_okay(grading, places) && open_locked(grading, places->ledger, &ledger->descriptor) &&
           read_rows(grading, ledger);
}

void objection_ledger_close(struct objection_ledger *ledger)
{
    if (ledger->descriptor >= 0) {
        flock(ledger->descriptor, LOCK_UN);
        close(ledger->descriptor);
        ledger->descriptor = -1;
    }
}

const struct objection_row *objection_ledger_find(const struct objection_ledger *ledger, const struct objection_key *key)
{
    for (size_t i = 0; i < ledger->count; i++) {
        const struct objection_row *row = &ledger->rows[i];
        if (text_equal(row->witness, key->witness) && text_equal(row->path, key->path) &&
            text_equal(row->function, key->function) && text_equal(row->input, key->input)) {
            return row;
        }
    }
    return NULL;
}

size_t objection_ledger_count(const struct objection_ledger *ledger, const struct objection_key *key)
{
    size_t count = 0;
    for (size_t i = 0; i < ledger->count; i++) {
        const struct objection_row *row = &ledger->rows[i];
        count += text_equal(row->witness, key->witness) && text_equal(row->path, key->path) &&
                         text_equal(row->function, key->function) ? 1 : 0;
    }
    return count;
}

static struct json_value *row_json(struct arena *arena, const struct objection_row *row)
{
    struct json_value *value = json_new(arena, JSON_OBJECT);
    json_put_text(arena, value, "witness", row->witness);
    json_put_text(arena, value, "task", row->task);
    json_put_text(arena, value, "head", row->head);
    json_put_text(arena, value, "caller", row->caller);
    json_put_text(arena, value, "path", row->path);
    json_put_text(arena, value, "function", row->function);
    json_put_text(arena, value, "input", row->input);
    json_put_text(arena, value, "answer", row->answer);
    json_put_literal(arena, value, "refused", json_boolean(arena, row->refused));
    return value;
}

bool objection_ledger_append(const struct grading *grading, struct objection_ledger *ledger, const struct objection_row *row)
{
    struct buffer line;
    buffer_start(&line, grading->arena);
    bool written = json_write_canonical(&line, row_json(grading->arena, row), grading->failure);
    buffer_add_byte(&line, '\n');
    written = written && file_write_all(ledger->descriptor, buffer_text(&line)) && fsync(ledger->descriptor) == 0;
    if (!written) {
        return grading_refuse(grading, "cannot write the ledger", text_of(""));
    }
    return append_row(grading, ledger, *row);
}
