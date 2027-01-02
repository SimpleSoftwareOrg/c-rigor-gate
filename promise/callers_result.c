#include "callers.h"

#include <stdio.h>
#include <string.h>

static uint32_t g_call_order[CALLERS_MAX_CALLS];
static uint32_t g_source_order[CALLERS_MAX_SOURCES];

static int word_rank(callers_word_t word)
{
    if (word == CALLERS_WORD_NOT_SHOWN) {
        return 2;
    }
    return word == CALLERS_WORD_UNDECIDED ? 1 : 0;
}

static void copy_call_verdict(callers_call_t *to, const callers_call_t *from)
{
    to->word = from->word;
    (void)snprintf(to->reason, sizeof to->reason, "%s", from->reason);
    to->given_count = from->given_count;
    for (uint32_t index = 0U; index < from->given_count; index++) {
        to->given[index] = from->given[index];
    }
}

static void merge_same_line(void)
{
    callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < context->caller.call_count; index++) {
        callers_call_t *call = &context->caller.calls[index];
        int worst = (int)index;
        for (uint32_t other = index + 1U; other < context->caller.call_count; other++) {
            callers_call_t *peer = &context->caller.calls[other];
            if (strcmp(peer->file, call->file) == 0 && peer->line == call->line &&
                word_rank(peer->word) > word_rank(context->caller.calls[worst].word)) {
                worst = (int)other;
            }
        }
        for (uint32_t other = 0U; other < context->caller.call_count; other++) {
            callers_call_t *peer = &context->caller.calls[other];
            if (strcmp(peer->file, call->file) == 0 && peer->line == call->line &&
                word_rank(context->caller.calls[worst].word) > word_rank(peer->word)) {
                copy_call_verdict(peer, &context->caller.calls[worst]);
            }
        }
    }
}

static void mark_result_call(callers_call_t *call, callers_word_t word, const char *reason)
{
    call->word = word;
    (void)snprintf(call->reason, sizeof call->reason, "%s", reason);
}

static int call_promise_index(const callers_call_t *call)
{
    callers_context_t *context = callers_context();
    for (uint32_t promise = 0U; promise < context->promise_count; promise++) {
        if (strcmp(context->promises[promise].name, call->callee) == 0) {
            return (int)promise;
        }
    }
    return -1;
}

static void finish_one_call(callers_call_t *call, bool has_construct, bool has_no_body)
{
    callers_context_t *context = callers_context();
    int promise_index = call_promise_index(call);
    const callers_promise_t *unbound =
        promise_index >= 0 && !context->promises[promise_index].binding.valid ? &context->promises[promise_index] : NULL;
    if (unbound != NULL) {
        callers_note_unbound(unbound);
    }
    if (call->construct || call->indirect) {
        mark_result_call(call, CALLERS_WORD_UNDECIDED, "construct");
    } else if (context->caller.caller_input_bad) {
        mark_result_call(call, CALLERS_WORD_UNDECIDED, "caller-input");
    } else if (unbound != NULL) {
        mark_result_call(call, CALLERS_WORD_UNDECIDED, unbound->reads_state ? "state" : "binding");
    } else if (has_no_body) {
        mark_result_call(call, CALLERS_WORD_UNDECIDED, "no-body");
    } else if (has_construct) {
        mark_result_call(call, CALLERS_WORD_UNDECIDED, "construct");
    }
}

static void downgrade_shown(const char *reason)
{
    callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < context->caller.call_count; index++) {
        callers_call_t *call = &context->caller.calls[index];
        if (call->word == CALLERS_WORD_SHOWN) {
            mark_result_call(call, CALLERS_WORD_UNDECIDED, reason);
        }
    }
}

void callers_finish_calls(bool has_construct, bool has_no_body)
{
    callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < context->caller.call_count; index++) {
        finish_one_call(&context->caller.calls[index], has_construct, has_no_body);
    }
    if (context->binding_hazard) {
        downgrade_shown("binding");
    }
    if (context->has_fault) {
        downgrade_shown("caller-fault");
    }
    if (context->state_hazard) {
        downgrade_shown("state");
    }
    for (uint32_t index = 0U; index < context->caller.call_count; index++) {
        callers_call_t *call = &context->caller.calls[index];
        if (call->word != CALLERS_WORD_NOT_SHOWN && call->word != CALLERS_WORD_SHOWN) {
            call->given_count = 0U;
        }
    }
    merge_same_line();
    for (uint32_t index = 0U; index < context->caller.call_count; index++) {
        callers_call_t *call = &context->caller.calls[index];
        call->under_own = call->word == CALLERS_WORD_SHOWN && context->caller.has_own;
    }
}

static void write_json_string(FILE *out, const char *text)
{
    (void)fputc('"', out);
    for (size_t index = 0U; text[index] != '\0'; index++) {
        unsigned char chr = (unsigned char)text[index];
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

static void write_input(FILE *out, const callers_call_t *call)
{
    (void)fputs(",\"input\":{", out);
    for (uint32_t index = 0U; index < call->given_count; index++) {
        if (index > 0U) {
            (void)fputc(',', out);
        }
        write_json_string(out, call->given[index].name);
        (void)fputc(':', out);
        (void)fputs(call->given[index].json_value, out);
    }
    (void)fputc('}', out);
}

static void write_call(FILE *out, const callers_call_t *call, const char *caller_name)
{
    (void)fputs("{\"callee\":", out);
    write_json_string(out, call->callee);
    (void)fputs(",\"file\":", out);
    write_json_string(out, call->file);
    if (call->word == CALLERS_WORD_NOT_SHOWN) {
        write_input(out, call);
    }
    (void)fprintf(out, ",\"line\":%u", call->line);
    if (call->reason[0] != '\0') {
        (void)fputs(",\"reason\":", out);
        write_json_string(out, call->reason);
    }
    if (call->under_own) {
        (void)fputs(",\"under\":", out);
        write_json_string(out, caller_name);
    }
    (void)fputs(",\"word\":", out);
    const char *word = call->word == CALLERS_WORD_SHOWN ? "shown" :
                       (call->word == CALLERS_WORD_NOT_SHOWN ? "not-shown" : "undecided");
    write_json_string(out, word);
    (void)fputc('}', out);
}

static bool call_before(const callers_call_t *left, const callers_call_t *right, uint32_t left_index,
                        uint32_t right_index)
{
    int file_order = strcmp(left->file, right->file);
    if (file_order != 0) {
        return file_order < 0;
    }
    if (left->line != right->line) {
        return left->line < right->line;
    }
    int callee_order = strcmp(left->callee, right->callee);
    if (callee_order != 0) {
        return callee_order < 0;
    }
    return left_index < right_index;
}

static void sort_call_order(void)
{
    callers_context_t *context = callers_context();
    uint32_t count = context->caller.call_count;
    for (uint32_t index = 0U; index < count; index++) {
        g_call_order[index] = index;
    }
    for (uint32_t index = 1U; index < count; index++) {
        uint32_t key = g_call_order[index];
        uint32_t pos = index;
        while (pos > 0U && call_before(&context->caller.calls[key], &context->caller.calls[g_call_order[pos - 1U]],
                                       key, g_call_order[pos - 1U])) {
            g_call_order[pos] = g_call_order[pos - 1U];
            pos--;
        }
        g_call_order[pos] = key;
    }
}

static void write_fault(FILE *out)
{
    callers_context_t *context = callers_context();
    if (!context->has_fault) {
        return;
    }
    (void)fputs(",\"fault\":{\"file\":", out);
    write_json_string(out, context->fault_file);
    (void)fprintf(out, ",\"line\":%u}", context->fault_line);
}

static void write_sources(FILE *out)
{
    const promise_source_list_t *list = promise_sources_active();
    for (uint32_t index = 0U; index < list->count; index++) {
        g_source_order[index] = index;
    }
    for (uint32_t index = 1U; index < list->count; index++) {
        uint32_t key = g_source_order[index];
        uint32_t pos = index;
        while (pos > 0U && strcmp(list->items[key].shown_path, list->items[g_source_order[pos - 1U]].shown_path) < 0) {
            g_source_order[pos] = g_source_order[pos - 1U];
            pos--;
        }
        g_source_order[pos] = key;
    }
    (void)fputc('[', out);
    for (uint32_t index = 0U; index < list->count; index++) {
        const promise_source_t *item = &list->items[g_source_order[index]];
        if (index > 0U) {
            (void)fputc(',', out);
        }
        (void)fputs("{\"path\":", out);
        write_json_string(out, item->shown_path);
        (void)fputs(",\"preprocessed_sha256\":", out);
        write_json_string(out, item->digest);
        (void)fputc('}', out);
    }
    (void)fputc(']', out);
}

bool callers_write_caller_entry(FILE *out, bool has_caller, const char *caller_name, const char *file, uint32_t line)
{
    callers_context_t *context = callers_context();
    sort_call_order();
    (void)fputs("{\"caller\":", out);
    if (has_caller) {
        write_json_string(out, caller_name);
    } else {
        (void)fputs("null", out);
    }
    (void)fputs(",\"calls\":[", out);
    for (uint32_t index = 0U; index < context->caller.call_count; index++) {
        if (index > 0U) {
            (void)fputc(',', out);
        }
        write_call(out, &context->caller.calls[g_call_order[index]], caller_name);
    }
    (void)fputc(']', out);
    write_fault(out);
    (void)fputs(",\"file\":", out);
    write_json_string(out, file != NULL ? file : "");
    (void)fprintf(out, ",\"line\":%u}", line);
    return ferror(out) == 0;
}

static uint32_t g_module_order[CALLERS_MAX_MODULE_ENTRIES];
static uint32_t g_reason_order[CALLERS_MAX_REASONS];
static char g_spool_chunk[2048];

static int module_entry_compare(uint32_t left, uint32_t right)
{
    callers_context_t *context = callers_context();
    const callers_module_entry_t *first = &context->module_entries[left];
    const callers_module_entry_t *second = &context->module_entries[right];
    int file_order = strcmp(first->file, second->file);
    if (file_order != 0) {
        return file_order;
    }
    if (first->line != second->line) {
        return first->line < second->line ? -1 : 1;
    }
    const char *first_name = first->has_caller ? first->caller : "";
    const char *second_name = second->has_caller ? second->caller : "";
    int name_order = strcmp(first_name, second_name);
    if (name_order != 0) {
        return name_order;
    }
    return left < right ? -1 : (left > right ? 1 : 0);
}

static void sort_module_order(uint32_t count)
{
    for (uint32_t index = 0U; index < count; index++) {
        g_module_order[index] = index;
    }
    for (uint32_t index = 1U; index < count; index++) {
        uint32_t key = g_module_order[index];
        uint32_t pos = index;
        while (pos > 0U && module_entry_compare(key, g_module_order[pos - 1U]) < 0) {
            g_module_order[pos] = g_module_order[pos - 1U];
            pos--;
        }
        g_module_order[pos] = key;
    }
}

static void sort_reason_order(uint32_t count)
{
    callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < count; index++) {
        g_reason_order[index] = index;
    }
    for (uint32_t index = 1U; index < count; index++) {
        uint32_t key = g_reason_order[index];
        uint32_t pos = index;
        while (pos > 0U && strcmp(context->totals.reasons[key].reason,
                                  context->totals.reasons[g_reason_order[pos - 1U]].reason) < 0) {
            g_reason_order[pos] = g_reason_order[pos - 1U];
            pos--;
        }
        g_reason_order[pos] = key;
    }
}

static bool write_spool_entry(FILE *out, FILE *spool, const callers_module_entry_t *entry)
{
    if (fseek(spool, entry->spool_offset, SEEK_SET) != 0) {
        return false;
    }
    size_t remaining = entry->spool_length;
    while (remaining > 0U) {
        size_t chunk = remaining < sizeof g_spool_chunk ? remaining : sizeof g_spool_chunk;
        size_t got = fread(g_spool_chunk, 1U, chunk, spool);
        if (got != chunk || fwrite(g_spool_chunk, 1U, got, out) != got) {
            return false;
        }
        remaining -= got;
    }
    return true;
}

static void write_counts(FILE *out)
{
    callers_context_t *context = callers_context();
    (void)fputs("],\"counts\":{\"calls\":", out);
    (void)fprintf(out, "%u,\"callers\":%u,\"not-shown\":%u,\"shown\":%u,\"undecided\":%u,\"undecided-reasons\":{",
                  context->totals.calls, context->totals.callers, context->totals.not_shown, context->totals.shown,
                  context->totals.undecided);
    sort_reason_order(context->totals.reason_count);
    for (uint32_t index = 0U; index < context->totals.reason_count; index++) {
        const callers_reason_count_t *item = &context->totals.reasons[g_reason_order[index]];
        if (index > 0U) {
            (void)fputc(',', out);
        }
        write_json_string(out, item->reason);
        (void)fprintf(out, ":%u", item->count);
    }
    (void)fputc('}', out);
    (void)fputc('}', out);
}

bool callers_write_module_result(const promise_opts_t *opts, const char *out_path, FILE *spool,
                                 callers_word_t *overall)
{
    callers_context_t *context = callers_context();
    *overall = context->totals.not_shown > 0U
                   ? CALLERS_WORD_NOT_SHOWN
                   : (context->totals.undecided > 0U ? CALLERS_WORD_UNDECIDED : CALLERS_WORD_SHOWN);
    FILE *out = fopen(out_path, "w");
    if (out == NULL) {
        return false;
    }
    sort_module_order(context->module_entry_count);
    (void)fputs("{\"callers\":[", out);
    for (uint32_t index = 0U; index < context->module_entry_count; index++) {
        if (index > 0U) {
            (void)fputc(',', out);
        }
        const callers_module_entry_t *entry = &context->module_entries[g_module_order[index]];
        if (!write_spool_entry(out, spool, entry)) {
            (void)fclose(out);
            return false;
        }
    }
    write_counts(out);
    (void)fputs(",\"schema\":\"promise-module-callers/2\",\"sources\":", out);
    write_sources(out);
    (void)fprintf(out, ",\"unwind\":%u}\n", opts->unwind);
    bool valid = ferror(out) == 0;
    return fclose(out) == 0 && valid;
}
