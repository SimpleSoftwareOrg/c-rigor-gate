#include "callers.h"

#include "guard.h"
#include "source_guard.h"

#include <stdio.h>
#include <string.h>

static callers_context_t g_callers_context;
static char g_names[PROMISE_MAX_PROMISES][PROMISE_NAME_MAX];
static char g_prepare_error[PROMISE_PATH_MAX + 128U];
static char g_promise_name_copy[PROMISE_NAME_MAX];

callers_context_t *callers_context(void)
{
    return &g_callers_context;
}

static bool prepare_fail(const char *message, const char **error)
{
    (void)snprintf(g_prepare_error, sizeof g_prepare_error, "%s", message);
    *error = g_prepare_error;
    return false;
}

/* The same checks as for the promise of a proof. They read the text as it was given: the text for the prover has names of the runner. */
static bool load_promise_text(const char *path, const char **error)
{
    const char *text = callers_context()->text;
    size_t length = 0U;
    if (!callers_text_read(path, &length, error)) {
        return false;
    }
    return callers_text_is_free(text, error) && promise_check_pragmas(text, length, error) && promise_check_no_reserved_names(text, length, error) &&
           promise_source_guard_check(text, length, path, error);
}

static int find_promise_file(const char *path)
{
    callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < context->promise_file_count; index++) {
        if (strcmp(context->promise_files[index].input_path, path) == 0) {
            return (int)index;
        }
    }
    return -1;
}

int callers_promise_named(const char *name)
{
    callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < context->promise_count; index++) {
        if (strcmp(context->promises[index].name, name) == 0) {
            return (int)index;
        }
    }
    return -1;
}

static bool parse_promise_record(uint32_t promise_index, const char *path, const char **error)
{
    callers_context_t *context = callers_context();
    callers_promise_t *promise = &context->promises[promise_index];
    bool found = false;
    if (!callers_lex_prototype(context->text, context->text_length, path, promise->name, &promise->proto, &found,
                               error)) {
        return false;
    }
    if (!found || !promise->proto.valid) {
        (void)snprintf(g_prepare_error, sizeof g_prepare_error, "promise prototype not found for %s",
                       promise->name);
        *error = g_prepare_error;
        return false;
    }
    if (!callers_lex_binding(context->text, context->text_length, path, promise->name, &promise->proto,
                             &promise->binding, error)) {
        return false;
    }
    if (promise->binding.valid) {
        const char *member_error = NULL;
        if (!callers_binding_check_members(context->text, context->text_length, path, promise->name,
                                           &promise->binding, &member_error)) {
            promise->binding.valid = false;
        }
    }
    (void)snprintf(g_promise_name_copy, sizeof g_promise_name_copy, "%s", promise->name);
    int wrote = snprintf(promise->original_name, sizeof promise->original_name, "ctest_original_%s", g_promise_name_copy);
    if (wrote < 0 || (size_t)wrote >= sizeof promise->original_name) {
        return prepare_fail("promised function name is too long", error);
    }
    return true;
}

static bool add_promise(uint32_t file_index, const char *name, const char **error)
{
    callers_context_t *context = callers_context();
    if (callers_promise_named(name) >= 0) {
        (void)snprintf(g_prepare_error, sizeof g_prepare_error, "%.120s has two promises: a call is checked against one, so keep one of them", name);
        *error = g_prepare_error;
        return false;
    }
    if (context->promise_count >= CALLERS_MAX_PROMISES) {
        return prepare_fail("too many promises", error);
    }
    uint32_t index = context->promise_count++;
    callers_promise_t *promise = &context->promises[index];
    memset(promise, 0, sizeof *promise);
    size_t name_length = strlen(name);
    if (name_length >= sizeof promise->name) {
        name_length = sizeof promise->name - 1U;
    }
    memcpy(promise->name, name, name_length);
    promise->name[name_length] = '\0';
    promise->file_index = file_index;
    return parse_promise_record(index, context->promise_files[file_index].input_path, error);
}

static bool add_promise_file(const char *path, const char **error)
{
    callers_context_t *context = callers_context();
    if (context->promise_file_count >= CALLERS_MAX_PROMISE_FILES) {
        return prepare_fail("too many promise files", error);
    }
    uint32_t index = context->promise_file_count++;
    callers_promise_file_t *file = &context->promise_files[index];
    memset(file, 0, sizeof *file);
    file->input_path = path;
    file->promise_start = context->promise_count;
    if (!load_promise_text(path, error)) {
        return false;
    }
    uint32_t count = 0U;
    if (!callers_discover_promises(context->text, context->text_length, g_names, &count, error)) {
        return false;
    }
    for (uint32_t item = 0U; item < count; item++) {
        if (!add_promise(index, g_names[item], error)) {
            return false;
        }
    }
    file->promise_count = context->promise_count - file->promise_start;
    return true;
}

/* The `requires` of a caller is assumed only when every call of it is checked against the same words, so only with a binding.
 * Without one, or for a static function that only has the same name, the caller may get anything. */
void callers_apply_own_promise(const callers_def_t *def, bool is_free)
{
    callers_caller_t *caller = &callers_context()->caller;
    int found = def->is_static ? -1 : callers_promise_named(def->name);
    const callers_promise_t *promise = found < 0 ? NULL : &callers_context()->promises[found];
    (void)snprintf(caller->program_name, sizeof caller->program_name, "%s", promise != NULL ? promise->original_name : def->name);
    caller->has_own = promise != NULL && promise->binding.valid && !is_free;
    caller->promise = caller->has_own ? promise : NULL;
}

void callers_note_unbound(const callers_promise_t *promise)
{
    callers_context_t *context = callers_context();
    context->state_hazard = context->state_hazard || promise->reads_state;
    context->binding_hazard = context->binding_hazard || !promise->reads_state;
}

bool callers_prepare_promises(const char **error)
{
    callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < context->options->promise_file_count; index++) {
        const char *path = context->options->promise_files[index];
        if (find_promise_file(path) >= 0) {
            return prepare_fail("promise file appears twice", error);
        }
        if (!add_promise_file(path, error)) {
            return false;
        }
    }
    return true;
}

static bool write_promise_file(uint32_t file_index, const char **error)
{
    callers_context_t *context = callers_context();
    callers_promise_file_t *file = &context->promise_files[file_index];
    size_t length = 0U;
    if (!callers_text_read(file->input_path, &length, error) || !callers_harness_begin(error) ||
        !callers_havoc_prototypes(error)) {
        return false;
    }
    for (uint32_t offset = 0U; offset < file->promise_count; offset++) {
        uint32_t index = file->promise_start + offset;
        if (!callers_make_stub(&context->promises[index], error)) {
            return false;
        }
    }
    if (context->caller.has_own && context->caller.promise->file_index == file_index &&
        !callers_make_own_entry(context->caller.promise, error)) {
        return false;
    }
    if (!callers_havoc_function(context->source_count + file_index, error)) {
        return false;
    }
    if (context->harness_overflow) {
        return prepare_fail("runner harness exceeds its buffer", error);
    }
    return callers_temp_write(context->text, context->text_length, NULL, 0U, context->harness,
                              context->harness_length, file->temp_path, error);
}

bool callers_build_promise_files(const char **error)
{
    callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < context->promise_file_count; index++) {
        if (!write_promise_file(index, error)) {
            return false;
        }
    }
    return true;
}
