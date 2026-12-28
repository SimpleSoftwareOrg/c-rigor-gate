#include "promises_output.h"

#include "buffer.h"
#include "file_io.h"
#include "json_write.h"
#include "pyrepr.h"
#include "utf8.h"

enum { CALLER_LIMIT = 20 };

static void add_hex_escape(struct buffer *out, unsigned char byte)
{
    buffer_add_string(out, "\\x");
    buffer_add_hex(out, byte, 2);
}

static void add_code_escape(struct buffer *out, unsigned long point)
{
    if (point <= 0xFF) {
        buffer_add_string(out, "\\x");
        buffer_add_hex(out, point, 2);
    } else if (point <= 0xFFFF) {
        buffer_add_string(out, "\\u");
        buffer_add_hex(out, point, 4);
    } else {
        buffer_add_string(out, "\\U");
        buffer_add_hex(out, point, 8);
    }
}

static void add_ascii_display(struct buffer *out, unsigned char byte, bool keep_lines)
{
    if ((byte == '\n' || byte == '\r') && keep_lines) {
        buffer_add_byte(out, (char)byte);
    } else if (byte == '\t') {
        buffer_add_string(out, "\\t");
    } else if (byte == '\n') {
        buffer_add_string(out, "\\n");
    } else if (byte == '\r') {
        buffer_add_string(out, "\\r");
    } else if (byte < ' ' || byte == 0x7F) {
        add_hex_escape(out, byte);
    } else {
        buffer_add_byte(out, (char)byte);
    }
}

static void add_wide_display(struct buffer *out, struct text value, size_t *offset)
{
    unsigned char byte = (unsigned char)value.bytes[*offset];
    size_t length = utf8_valid_length(value, *offset);
    if (length == 0) {
        add_hex_escape(out, byte);
        (*offset)++;
        return;
    }
    size_t decoded = 0;
    unsigned long point = utf8_decode(value, *offset, &decoded);
    if (pyrepr_is_hidden(point)) {
        add_code_escape(out, point);
    } else {
        buffer_add(out, value.bytes + *offset, length);
    }
    *offset += length;
}

static void add_display_value(struct buffer *out, struct text value, bool keep_lines)
{
    size_t offset = 0;
    while (offset < value.length) {
        unsigned char byte = (unsigned char)value.bytes[offset];
        if (byte < 0x80) {
            add_ascii_display(out, byte, keep_lines);
            offset++;
        } else {
            add_wide_display(out, value, &offset);
        }
    }
}

static void add_display(struct buffer *out, struct text value)
{
    add_display_value(out, value, false);
}

static struct text display_text(struct arena *arena, struct text value, bool keep_lines)
{
    struct buffer out;
    buffer_start(&out, arena);
    add_display_value(&out, value, keep_lines);
    return buffer_text(&out);
}

static size_t line_end(struct text value, size_t start)
{
    size_t end = start;
    while (end < value.length && value.bytes[end] != '\n' && value.bytes[end] != '\r') {
        end++;
    }
    return end;
}

static size_t line_next(struct text value, size_t end)
{
    if (end >= value.length) {
        return end;
    }
    bool pair = end + 1 < value.length && value.bytes[end] == '\r' && value.bytes[end + 1] == '\n';
    return end + (pair ? 2 : 1);
}

static bool next_line(struct text value, size_t *offset, struct text *line)
{
    if (*offset > value.length) {
        return false;
    }
    if (*offset == value.length) {
        if (*offset != 0) {
            return false;
        }
        *offset = value.length + 1;
        *line = (struct text){value.bytes, 0};
        return true;
    }
    size_t end = line_end(value, *offset);
    *line = (struct text){value.bytes + *offset, end - *offset};
    *offset = line_next(value, end);
    return true;
}

static void add_callers(struct buffer *out, const struct promise_entry *entry)
{
    buffer_add_string(out, entry->caller_count == 0 ? "none" : "");
    size_t limit = entry->caller_count < CALLER_LIMIT ? entry->caller_count : CALLER_LIMIT;
    for (size_t index = 0; index < limit; index++) {
        buffer_add_string(out, index == 0 ? "" : " ");
        add_display(out, entry->callers[index]);
    }
    if (entry->caller_count > limit) {
        buffer_add_string(out, " (");
        buffer_add_unsigned(out, entry->caller_count);
        buffer_add_string(out, " total)");
    }
}

static bool print_lines(struct command *command, char prefix, struct text_list lines)
{
    for (size_t index = 0; index < lines.count; index++) {
        size_t offset = 0;
        struct text line;
        while (next_line(lines.items[index], &offset, &line)) {
            struct buffer out;
            command_message(command, &out);
            buffer_add_byte(&out, prefix);
            add_display(&out, line);
            if (!command_print(command, &out)) {
                return false;
            }
        }
    }
    return true;
}

static void add_annotation_start(struct buffer *out, bool *any)
{
    buffer_add_string(out, *any ? "; " : " (");
    *any = true;
}

static void add_text_annotations(struct buffer *out, const struct promise_entry *entry)
{
    bool any = false;
    if (entry->approval == PROMISE_APPROVAL_APPROVED || entry->approval == PROMISE_APPROVAL_NOT_APPROVED) {
        add_annotation_start(out, &any);
        buffer_add_string(out, entry->approval == PROMISE_APPROVAL_APPROVED ? "approved" : "not approved");
    }
    if (entry->reason.length > 0) {
        add_annotation_start(out, &any);
        add_display(out, entry->reason);
    }
    if (entry->not_proved) {
        add_annotation_start(out, &any);
        buffer_add_string(out, "not proved");
        if (entry->not_proved_reason.length > 0) {
            buffer_add_string(out, ": ");
            add_display(out, entry->not_proved_reason);
        }
    }
    if (any) {
        buffer_add_byte(out, ')');
    }
}

static bool print_header(struct command *command, const struct promise_entry *entry)
{
    struct buffer header;
    command_message(command, &header);
    buffer_add_string(&header, entry->word);
    buffer_add_byte(&header, ' ');
    add_display(&header, entry->path);
    buffer_add_string(&header, ": ");
    add_display(&header, entry->name);
    add_text_annotations(&header, entry);
    return command_print(command, &header);
}

static bool print_entry_lines(struct command *command, const struct promise_entry *entry)
{
    if (entry->kind == PROMISE_REMOVED || entry->kind == PROMISE_CHANGED) {
        if (!print_lines(command, '-', entry->old_lines)) {
            return false;
        }
    }
    if (entry->kind == PROMISE_NEW || entry->kind == PROMISE_CHANGED) {
        return print_lines(command, '+', entry->new_lines);
    }
    return true;
}

static bool print_entry(struct command *command, const struct promise_entry *entry)
{
    if (!print_header(command, entry) || !print_entry_lines(command, entry)) {
        return false;
    }
    struct buffer line;
    command_message(command, &line);
    buffer_add_string(&line, "callers: ");
    add_callers(&line, entry);
    return command_print(command, &line);
}

static bool print_binding_notice(struct command *command, const struct promise_report *report)
{
    if (report->result_binding != PROMISE_BINDING_UNBOUND) {
        return true;
    }
    struct buffer line;
    command_message(command, &line);
    buffer_add_string(&line, "result not bound to these commits");
    return command_print(command, &line);
}

bool promises_print_text(struct command *command, const struct promise_report *report)
{
    if (report->changed_count == 0) {
        return true;
    }
    for (size_t index = 0; index < report->count; index++) {
        if (report->items[index].kind != PROMISE_UNCHANGED && !print_entry(command, &report->items[index])) {
            return false;
        }
    }
    struct buffer summary;
    command_message(command, &summary);
    buffer_add_unsigned(&summary, report->unchanged_count);
    buffer_add_string(&summary, " unchanged");
    return command_print(command, &summary) && print_binding_notice(command, report);
}

static struct json_value *lines_json(struct arena *arena, struct text_list lines)
{
    struct json_value *array = json_sized(arena, JSON_ARRAY, lines.count);
    for (size_t index = 0; index < lines.count; index++) {
        struct text shown = display_text(arena, lines.items[index], true);
        json_append(arena, array, json_string(arena, shown));
    }
    return array;
}

static struct json_value *callers_json(struct arena *arena, const struct promise_entry *entry)
{
    struct json_value *array = json_sized(arena, JSON_ARRAY, entry->caller_count);
    for (size_t index = 0; index < entry->caller_count; index++) {
        struct text shown = display_text(arena, entry->callers[index], false);
        json_append(arena, array, json_string(arena, shown));
    }
    return array;
}

static struct json_value *entry_json(struct arena *arena, const struct promise_entry *entry)
{
    struct json_value *object = json_new(arena, JSON_OBJECT);
    struct text_list empty = {NULL, 0};
    bool has_old = entry->kind == PROMISE_REMOVED || entry->kind == PROMISE_CHANGED;
    bool has_new = entry->kind == PROMISE_NEW || entry->kind == PROMISE_CHANGED;
    struct text_list old_lines = has_old ? entry->old_lines : empty;
    struct text_list new_lines = has_new ? entry->new_lines : empty;
    json_put_literal(arena, object, "callers", callers_json(arena, entry));
    json_put_literal(arena, object, "name", json_string(arena, entry->name));
    json_put_literal(arena, object, "new", lines_json(arena, new_lines));
    json_put_literal(arena, object, "old", lines_json(arena, old_lines));
    json_put_literal(arena, object, "path", json_string(arena, display_text(arena, entry->shown, false)));
    json_put_literal(arena, object, "status", json_string(arena, text_of(entry->word)));
    if (entry->reason.length > 0) {
        json_put_literal(arena, object, "reason", json_string(arena, display_text(arena, entry->reason, false)));
    }
    return object;
}

bool promises_write_json(struct command *command, const struct promise_report *report, const char *path)
{
    if (path == NULL) {
        return true;
    }
    struct arena *arena = command_arena(command);
    struct json_value *document = json_new(arena, JSON_OBJECT);
    struct json_value *array = json_sized(arena, JSON_ARRAY, report->changed_count);
    for (size_t index = 0; index < report->count; index++) {
        if (report->items[index].kind != PROMISE_UNCHANGED) {
            json_append(arena, array, entry_json(arena, &report->items[index]));
        }
    }
    json_put_literal(arena, document, "base", json_string(arena, report->base));
    json_put_literal(arena, document, "head", json_string(arena, report->head));
    json_put_literal(arena, document, "promises", array);
    json_put_literal(arena, document, "schema", json_literal(arena, "promises/1"));
    json_put_literal(arena, document, "unchanged", json_integer(arena, (long long)report->unchanged_count));
    struct text bytes;
    return json_canonical_bytes(arena, document, &bytes, command_failure(command)) &&
           file_write_atomic(arena, path, bytes, command_failure(command));
}

static size_t max_backtick_run(struct text value)
{
    size_t best = 0;
    size_t run = 0;
    for (size_t index = 0; index < value.length; index++) {
        run = value.bytes[index] == '`' ? run + 1 : 0;
        best = run > best ? run : best;
    }
    return best;
}

static void add_markdown_code(struct buffer *out, struct text value)
{
    struct text shown = display_text(out->arena, value, false);
    size_t fence = max_backtick_run(shown) + 1;
    bool pad = shown.length > 0 && (shown.bytes[0] == '`' || shown.bytes[shown.length - 1] == '`' ||
                                    (shown.bytes[0] == ' ' && shown.bytes[shown.length - 1] == ' '));
    for (size_t index = 0; index < fence; index++) {
        buffer_add_byte(out, '`');
    }
    buffer_add_string(out, pad ? " " : "");
    buffer_add_text(out, shown);
    buffer_add_string(out, pad ? " " : "");
    for (size_t index = 0; index < fence; index++) {
        buffer_add_byte(out, '`');
    }
}

static void add_markdown_approval(struct buffer *out, const struct promise_entry *entry, bool *any)
{
    if (entry->approval != PROMISE_APPROVAL_APPROVED && entry->approval != PROMISE_APPROVAL_NOT_APPROVED) {
        return;
    }
    buffer_add_string(out, " (");
    buffer_add_string(out, entry->approval == PROMISE_APPROVAL_APPROVED ? "approved" : "not approved");
    *any = true;
}

static void add_markdown_separator(struct buffer *out, bool *any)
{
    buffer_add_string(out, *any ? "; " : " (");
    *any = true;
}

static void add_markdown_reason(struct buffer *out, const struct promise_entry *entry, bool *any)
{
    if (entry->reason.length == 0) {
        return;
    }
    add_markdown_separator(out, any);
    add_markdown_code(out, entry->reason);
}

static void add_markdown_not_proved(struct buffer *out, const struct promise_entry *entry, bool *any)
{
    if (!entry->not_proved) {
        return;
    }
    add_markdown_separator(out, any);
    buffer_add_string(out, "not proved");
    if (entry->not_proved_reason.length > 0) {
        buffer_add_string(out, ": ");
        add_markdown_code(out, entry->not_proved_reason);
    }
}

static void add_markdown_annotations(struct buffer *out, const struct promise_entry *entry)
{
    bool any = false;
    add_markdown_approval(out, entry, &any);
    add_markdown_reason(out, entry, &any);
    add_markdown_not_proved(out, entry, &any);
    if (any) {
        buffer_add_byte(out, ')');
    }
}

static void add_markdown_heading(struct buffer *out, const struct promise_entry *entry)
{
    buffer_add_string(out, "## ");
    buffer_add_string(out, entry->word);
    buffer_add_byte(out, ' ');
    add_markdown_code(out, entry->path);
    buffer_add_string(out, ": ");
    add_markdown_code(out, entry->name);
    add_markdown_annotations(out, entry);
    buffer_add_string(out, "\n\n");
}

static void add_code_block(struct buffer *out, struct text_list lines)
{
    for (size_t index = 0; index < lines.count; index++) {
        size_t offset = 0;
        struct text line;
        while (next_line(lines.items[index], &offset, &line)) {
            buffer_add_string(out, "    ");
            add_display(out, line);
            buffer_add_byte(out, '\n');
        }
    }
}

static void add_markdown_side(struct buffer *out, const char *label, struct text_list lines)
{
    if (lines.count == 0) {
        return;
    }
    buffer_add_string(out, label);
    buffer_add_string(out, ":\n\n");
    add_code_block(out, lines);
    buffer_add_byte(out, '\n');
}

static void add_markdown_sides(struct buffer *out, const struct promise_entry *entry)
{
    if (entry->kind == PROMISE_REMOVED || entry->kind == PROMISE_CHANGED) {
        add_markdown_side(out, "Old", entry->old_lines);
    }
    if (entry->kind == PROMISE_NEW || entry->kind == PROMISE_CHANGED) {
        add_markdown_side(out, "New", entry->new_lines);
    }
}

static void add_markdown_callers(struct buffer *out, const struct promise_entry *entry)
{
    buffer_add_string(out, "Callers: ");
    if (entry->caller_count == 0) {
        buffer_add_string(out, "none");
    }
    size_t limit = entry->caller_count < CALLER_LIMIT ? entry->caller_count : CALLER_LIMIT;
    for (size_t index = 0; index < limit; index++) {
        if (index > 0) {
            buffer_add_byte(out, ' ');
        }
        add_markdown_code(out, entry->callers[index]);
    }
    if (entry->caller_count > limit) {
        buffer_add_string(out, " (");
        buffer_add_unsigned(out, entry->caller_count);
        buffer_add_string(out, " total)");
    }
}

static void add_markdown_entry(struct buffer *out, const struct promise_entry *entry)
{
    add_markdown_heading(out, entry);
    add_markdown_sides(out, entry);
    add_markdown_callers(out, entry);
    buffer_add_string(out, "\n\n");
}

bool promises_write_markdown(struct command *command, const struct promise_report *report, const char *path)
{
    if (path == NULL) {
        return true;
    }
    struct buffer out;
    buffer_start(&out, command_arena(command));
    for (size_t index = 0; index < report->count; index++) {
        if (report->items[index].kind != PROMISE_UNCHANGED) {
            add_markdown_entry(&out, &report->items[index]);
        }
    }
    return file_write_atomic(command_arena(command), path, buffer_text(&out), command_failure(command));
}
