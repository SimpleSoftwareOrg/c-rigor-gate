#include "callers.h"

#include "guard.h"
#include "source_lex.h"

#include <stdio.h>
#include <string.h>

static callers_rename_t g_renames[64];
static callers_proto_t g_source_proto;
static char g_scan_callee[PROMISE_NAME_MAX];
static char g_injection[2048];
static callers_rename_t g_rename_key;
static callers_rename_t g_prefix_rename;
static char g_prefix_text[PROMISE_PATH_MAX + 32U];

static bool source_word(const char *text, callers_tok_t token, const char *word)
{
    size_t length = strlen(word);
    return token.len == length && memcmp(text + token.off, word, length) == 0;
}

static bool source_ident(const char *text, callers_tok_t token)
{
    return token.kind == (uint8_t)SRC_TOK_IDENT && text != NULL;
}

static int find_stub_promise(const char *text, callers_tok_t token, char *name_out, size_t cap)
{
    callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < context->promise_count; index++) {
        const char *name = context->promises[index].name;
        size_t length = strlen(name);
        if (token.len == length && memcmp(text + token.off, name, length) == 0) {
            if (name_out != NULL) {
                (void)snprintf(name_out, cap, "%s", name);
            }
            return (int)index;
        }
    }
    return -1;
}

static bool has_static_definition(uint32_t source_index, const char *name)
{
    callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < context->def_count; index++) {
        const callers_def_t *def = &context->defs[index];
        if (def->source_index == source_index && def->is_static && strcmp(def->name, name) == 0) {
            return true;
        }
    }
    return false;
}

static bool add_call_record(const char *callee, const char *file, uint32_t line, bool indirect)
{
    callers_context_t *context = callers_context();
    if (context->caller.call_count >= CALLERS_MAX_CALLS) {
        return false;
    }
    callers_call_t *call = &context->caller.calls[context->caller.call_count++];
    memset(call, 0, sizeof *call);
    (void)snprintf(call->callee, sizeof call->callee, "%s", callee);
    (void)snprintf(call->file, sizeof call->file, "%s", file != NULL ? file : "");
    call->line = line;
    call->indirect = indirect;
    return true;
}

bool callers_add_construct_call(const char *callee, const char *file, uint32_t line, const char **error)
{
    callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < context->caller.call_count; index++) {
        callers_call_t *call = &context->caller.calls[index];
        if (!call->in_program && strcmp(call->callee, callee) == 0 && strcmp(call->file, file) == 0 && call->line == line) {
            call->in_program = true;
            return true;
        }
    }
    if (!add_call_record(callee, file, line, false)) {
        *error = "too many calls in caller";
        return false;
    }
    context->caller.calls[context->caller.call_count - 1U].construct = true;
    context->caller.calls[context->caller.call_count - 1U].in_program = true;
    return true;
}

static bool token_is_member_access(const char *text, const callers_tok_t *tokens, uint32_t index)
{
    return index > 0U && callers_member_sign(text, tokens[index - 1U].off);
}

static bool body_declaration_token(const char *text, callers_tok_t token)
{
    if (source_word(text, token, "extern") || source_word(text, token, "static") ||
        source_word(text, token, "typedef") || source_word(text, token, "register") ||
        source_word(text, token, "auto") || source_word(text, token, "const") ||
        source_word(text, token, "volatile") || source_word(text, token, "signed") ||
        source_word(text, token, "unsigned") || source_word(text, token, "void") ||
        source_word(text, token, "char") || source_word(text, token, "short") ||
        source_word(text, token, "int") || source_word(text, token, "long") ||
        source_word(text, token, "float") || source_word(text, token, "double") ||
        source_word(text, token, "_Bool") || source_word(text, token, "struct") ||
        source_word(text, token, "union") || source_word(text, token, "enum")) {
        return true;
    }
    return false;
}

static bool body_is_declaration(const char *text, const callers_tok_t *tokens, uint32_t index)
{
    for (int at = (int)index - 1; at >= 0; at--) {
        callers_tok_t token = tokens[at];
        if (source_word(text, token, ";") || source_word(text, token, "{") || source_word(text, token, "}")) {
            return false;
        }
        if (source_word(text, token, "=") || source_word(text, token, "return") ||
            source_word(text, token, ")") || source_word(text, token, "?") ||
            source_word(text, token, "if") || source_word(text, token, "while") ||
            source_word(text, token, "for") || source_word(text, token, "switch") ||
            source_word(text, token, "case")) {
            return false;
        }
        if (body_declaration_token(text, token)) {
            return true;
        }
    }
    return false;
}

static bool scan_body_calls(const char *text, uint32_t source_index)
{
    callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < context->body_count; index++) {
        callers_tok_t token = context->body[index];
        if (!source_ident(text, token)) {
            continue;
        }
        if (find_stub_promise(text, token, g_scan_callee, sizeof g_scan_callee) < 0) {
            continue;
        }
        if (has_static_definition(source_index, g_scan_callee) ||
            token_is_member_access(text, context->body, index) ||
            body_is_declaration(text, context->body, index)) {
            continue;
        }
        /* Without a call behind it the address is taken here, and nobody follows where it is called. */
        bool is_call = index + 1U < context->body_count && source_word(text, context->body[index + 1U], "(");
        if (!add_call_record(g_scan_callee, src_lex_file(token.file_id), token.line, !is_call)) {
            return false;
        }
    }
    return true;
}

static bool build_prototype_text(const callers_promise_t *promise, uint32_t line, const char *file,
                                 char *out, size_t cap)
{
    size_t used = 0U;
    int wrote = snprintf(out, cap, "# 1 \"%s\"\nextern %s %s(", PROMISE_HARNESS_FILE,
                         promise->proto.return_type, promise->name);
    if (wrote < 0 || (size_t)wrote >= cap) {
        return false;
    }
    used = (size_t)wrote;
    if (promise->proto.param_count == 0U) {
        wrote = snprintf(out + used, cap - used, "void");
        if (wrote < 0 || (size_t)wrote >= cap - used) {
            return false;
        }
        used += (size_t)wrote;
    }
    for (uint32_t index = 0U; index < promise->proto.param_count; index++) {
        wrote = snprintf(out + used, cap - used, "%s%s", index == 0U ? "" : ", ",
                         promise->proto.params[index].type_decl);
        if (wrote < 0 || (size_t)wrote >= cap - used) {
            return false;
        }
        used += (size_t)wrote;
    }
    wrote = snprintf(out + used, cap - used, ");\n# %u \"%s\"\n", line, file);
    return wrote >= 0 && (size_t)wrote < cap - used;
}

static size_t line_start_offset(const char *text, size_t offset)
{
    size_t start = offset;
    while (start > 0U && text[start - 1U] != '\n') {
        start--;
    }
    return start;
}

static void sort_renames(callers_rename_t *renames, uint32_t count)
{
    for (uint32_t index = 1U; index < count; index++) {
        g_rename_key = renames[index];
        uint32_t pos = index;
        while (pos > 0U && (renames[pos - 1U].offset > g_rename_key.offset ||
               (renames[pos - 1U].offset == g_rename_key.offset &&
                renames[pos - 1U].length > g_rename_key.length))) {
            renames[pos] = renames[pos - 1U];
            pos--;
        }
        renames[pos] = g_rename_key;
    }
}

static bool append_rename(uint32_t *count, const char *error_text, const char **error)
{
    if (*count >= 64U) {
        *error = error_text;
        return false;
    }
    return true;
}

static const callers_promise_t *promise_for_def(const callers_def_t *def)
{
    callers_context_t *context = callers_context();
    for (uint32_t promise = 0U; promise < context->promise_count; promise++) {
        const callers_promise_t *item = &context->promises[promise];
        if (strcmp(item->name, def->name) == 0) {
            return item;
        }
    }
    return NULL;
}

static bool append_def_renames(const char *text, const callers_def_t *def, const callers_promise_t *item,
                               callers_rename_t *renames, uint32_t *rename_count, const char **error)
{
    if (!append_rename(rename_count, "too many function renames in one source", error)) {
        return false;
    }
    callers_rename_t *rename = &renames[(*rename_count)++];
    rename->offset = def->offset;
    rename->length = def->token_length;
    (void)snprintf(rename->replacement, sizeof rename->replacement, "%s", item->original_name);
    if (!build_prototype_text(item, def->line, def->file, g_injection, sizeof g_injection) ||
        !append_rename(rename_count, "too many function renames in one source", error)) {
        if (*error == NULL) {
            *error = "promise prototype is too long";
        }
        return false;
    }
    callers_rename_t *inject = &renames[(*rename_count)++];
    inject->offset = line_start_offset(text, def->offset);
    inject->length = 0U;
    (void)snprintf(inject->replacement, sizeof inject->replacement, "%s", g_injection);
    return true;
}

/* The body has another name in the prover's program, so `__func__` in it becomes the name that the function has in the product. */
static bool append_own_names(const char *text, const callers_def_t *def, callers_rename_t *renames, uint32_t *rename_count, const char **error)
{
    src_lex_t lex;
    src_tok_t token;
    src_lex_init(&lex, text + def->body_start, def->body_end - def->body_start, def->file);
    while (src_lex_next(&lex, &token) && token.kind != SRC_TOK_EOF) {
        if (token.kind != SRC_TOK_IDENT || !src_lex_tok_equals(&lex, &token, "__func__")) {
            continue;
        }
        if (!append_rename(rename_count, "too many function renames in one source", error)) {
            return false;
        }
        callers_rename_t *rename = &renames[(*rename_count)++];
        rename->offset = def->body_start + token.off;
        rename->length = token.len;
        (void)snprintf(rename->replacement, sizeof rename->replacement, "\"%s\"", def->name);
    }
    if (lex.error != NULL) {
        *error = lex.error;
        return false;
    }
    return true;
}

static bool rename_for_defs(const char *text, const callers_def_t *defs, uint32_t start, uint32_t end,
                            callers_rename_t *renames, uint32_t *rename_count, const char **error)
{
    *rename_count = 0U;
    for (uint32_t index = start; index < end; index++) {
        if (defs[index].is_static) {
            continue;
        }
        const callers_promise_t *item = promise_for_def(&defs[index]);
        if (item != NULL && (!append_def_renames(text, &defs[index], item, renames, rename_count, error) ||
                             !append_own_names(text, &defs[index], renames, rename_count, error))) {
            return false;
        }
    }
    sort_renames(renames, *rename_count);
    return true;
}

static bool source_appendix(uint32_t source_index, const char **error)
{
    callers_context_t *context = callers_context();
    bool needs_entry = context->sources[source_index].is_caller_source && !context->caller.has_own;
    if (needs_entry) {
        if (!callers_make_caller_entry(error)) {
            return false;
        }
    } else if (!callers_harness_begin(error)) {
        return false;
    }
    if (context->harness_overflow) {
        *error = "runner harness exceeds its buffer";
        return false;
    }
    return callers_havoc_function(source_index, error);
}

static bool prepare_renames(uint32_t source_index, const char *text, uint32_t def_start, uint32_t def_end,
                            uint32_t *rename_count, const char **error)
{
    callers_context_t *context = callers_context();
    if (!rename_for_defs(text, context->defs, def_start, def_end, g_renames, rename_count, error)) {
        return false;
    }
    if (*rename_count >= 64U) {
        *error = "too many function renames in one source";
        return false;
    }
    (void)snprintf(g_prefix_text, sizeof g_prefix_text, "# 1 \"%s\"\n", context->sources[source_index].shown_path);
    g_prefix_rename.offset = 0U;
    g_prefix_rename.length = 0U;
    (void)snprintf(g_prefix_rename.replacement, sizeof g_prefix_rename.replacement, "%s", g_prefix_text);
    g_renames[(*rename_count)++] = g_prefix_rename;
    sort_renames(g_renames, *rename_count);
    return true;
}

static bool write_source_file(uint32_t source_index, const char *text, size_t length, uint32_t def_start,
                              uint32_t def_end, const char **error)
{
    callers_context_t *context = callers_context();
    uint32_t rename_count = 0U;
    if (!prepare_renames(source_index, text, def_start, def_end, &rename_count, error)) {
        return false;
    }
    if (!source_appendix(source_index, error)) {
        return false;
    }
    return callers_temp_write(text, length, g_renames, rename_count, context->harness,
                              context->harness_length, context->sources[source_index].temp_path, error);
}

static void remember_caller_file(uint32_t def_start, uint32_t source_index)
{
    callers_context_t *context = callers_context();
    for (uint32_t index = def_start; index < context->def_count; index++) {
        const callers_def_t *def = &context->defs[index];
        if (def->source_index == source_index && strcmp(def->name, context->caller.name) == 0) {
            (void)snprintf(context->caller.file, sizeof context->caller.file, "%s", def->file);
            return;
        }
    }
}

static bool handle_caller_found(uint32_t index, uint32_t def_start, const char **error)
{
    callers_context_t *context = callers_context();
    if (context->caller.found) {
        *error = "caller function has more than one definition";
        return false;
    }
    context->caller.found = true;
    context->caller.source_index = index;
    context->caller.proto = g_source_proto;
    context->caller.caller_input_bad = !context->caller.has_own && g_source_proto.bad_params;
    context->sources[index].is_caller_source = true;
    remember_caller_file(def_start, index);
    if (!scan_body_calls(context->text, index)) {
        *error = "too many calls in caller";
        return false;
    }
    return true;
}

bool callers_sources_setup(const char **error)
{
    callers_context_t *context = callers_context();
    const promise_source_list_t *list = promise_sources_active();
    context->source_count = list->count;
    if (context->source_count == 0U) {
        *error = "no source files";
        return false;
    }
    for (uint32_t index = 0U; index < list->count; index++) {
        context->sources[index].input_path = list->items[index].file_path;
        context->sources[index].shown_path = list->items[index].shown_path;
        context->sources[index].is_caller_source = false;
        context->sources[index].temp_path[0] = '\0';
    }
    return true;
}

bool callers_collect_source_defs(const char **error)
{
    callers_context_t *context = callers_context();
    const promise_source_list_t *list = promise_sources_active();
    context->def_count = 0U;
    for (uint32_t index = 0U; index < context->source_count; index++) {
        size_t length = 0U;
        if (!callers_text_read(list->items[index].file_path, &length, error)) {
            return false;
        }
        if (!callers_text_is_free(context->text, error) ||
            !callers_lex_scan_defs(context->text, length, list->items[index].shown_path, index, error)) {
            return false;
        }
    }
    return true;
}

bool callers_annotate_sources(const char **error)
{
    callers_context_t *context = callers_context();
    const promise_source_list_t *list = promise_sources_active();
    for (uint32_t index = 0U; index < context->source_count; index++) {
        size_t length = 0U;
        if (!callers_text_read(list->items[index].file_path, &length, error)) {
            return false;
        }
        if (!callers_lex_annotate_source(context->text, length, list->items[index].shown_path, index, error)) {
            return false;
        }
    }
    return true;
}

static bool source_def_range(uint32_t source_index, uint32_t *start, uint32_t *end)
{
    callers_context_t *context = callers_context();
    bool found = false;
    for (uint32_t index = 0U; index < context->def_count; index++) {
        if (context->defs[index].source_index != source_index) {
            continue;
        }
        if (!found) {
            *start = index;
            found = true;
        }
        *end = index + 1U;
    }
    return found;
}

static bool scan_caller_source(uint32_t index, const char **error)
{
    callers_context_t *context = callers_context();
    const promise_source_list_t *list = promise_sources_active();
    size_t length = 0U;
    if (!callers_text_read(list->items[index].file_path, &length, error)) {
        return false;
    }
    if (!callers_text_is_free(context->text, error)) {
        return false;
    }
    uint32_t def_start = 0U;
    uint32_t def_end = 0U;
    (void)source_def_range(index, &def_start, &def_end);
    if (index != context->options->caller_def_source) {
        return write_source_file(index, context->text, length, def_start, def_end, error);
    }
    bool found = false;
    uint32_t body_start = 0U;
    uint32_t body_count = 0U;
    if (!callers_lex_function(context->text, length, list->items[index].shown_path, context->caller.name,
                              &g_source_proto, &found, &body_start, &body_count, error)) {
        return false;
    }
    if (found && !handle_caller_found(index, def_start, error)) {
        return false;
    }
    return write_source_file(index, context->text, length, def_start, def_end, error);
}

bool callers_scan_caller_sources(const char **error)
{
    callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < context->source_count; index++) {
        if (!scan_caller_source(index, error)) {
            return false;
        }
    }
    if (!context->caller.found) {
        *error = "caller function not found in sources";
        return false;
    }
    return true;
}

int callers_inputs_append(char **argv, int argc)
{
    callers_context_t *context = callers_context();
    int count = argc;
    for (uint32_t index = 0U; index < context->promise_file_count; index++) {
        if (context->promise_files[index].temp_path[0] != '\0') {
            argv[count++] = context->promise_files[index].temp_path;
        }
    }
    for (uint32_t index = 0U; index < context->source_count; index++) {
        if (context->sources[index].temp_path[0] != '\0') {
            argv[count++] = context->sources[index].temp_path;
        }
    }
    if (promise_model_path() != NULL) {
        argv[count++] = (char *)promise_model_path();
    }
    return count;
}
