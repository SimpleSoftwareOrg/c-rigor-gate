#include "callers.h"

#include "guard.h"

#include <stdio.h>
#include <string.h>

static char g_harness_type[CALLERS_DECL_TEXT];
static char g_harness_cast[CALLERS_DECL_TEXT];

static bool harness_fail(const char **error)
{
    *error = "runner harness exceeds its buffer";
    return false;
}

static void clean_cast_type(const char *input, char *output, size_t cap)
{
    size_t used = 0U;
    size_t index = 0U;
    while (input[index] != '\0' && used + 1U < cap) {
        while (input[index] == ' ' || input[index] == '\t') {
            index++;
        }
        size_t start = index;
        while (input[index] != '\0' && input[index] != ' ' && input[index] != '\t') {
            index++;
        }
        if (start == index) {
            break;
        }
        size_t length = index - start;
        bool drop = (length == 5U && memcmp(input + start, "const", 5U) == 0) ||
                    (length == 8U && memcmp(input + start, "volatile", 8U) == 0);
        if (drop) {
            continue;
        }
        if (used > 0U && used + 1U < cap) {
            output[used++] = ' ';
        }
        size_t copy = length < cap - 1U - used ? length : cap - 1U - used;
        memcpy(output + used, input + start, copy);
        used += copy;
    }
    output[used] = '\0';
}

bool callers_harness_begin(const char **error)
{
    callers_harness_reset();
    if (!callers_harness_append("\n# 1 \"", strlen("\n# 1 \"")) ||
        !callers_harness_append(PROMISE_HARNESS_FILE, strlen(PROMISE_HARNESS_FILE)) ||
        !callers_harness_append("\"\n", 2U)) {
        return harness_fail(error);
    }
    return true;
}

/* A stopped program makes no further call, so a path ends here. A promise whose `requires` may stop has no binding (callers_requires.c). */
static bool append_trap(const char **error)
{
    bool ok = callers_harness_printf("void __builtin_trap(void) {\n    __CPROVER_assume(0);\n}\n");
    return ok ? true : harness_fail(error);
}

static bool begin_entry(const char **error)
{
    bool ok = callers_harness_printf("void ctest_callers_entry(void) {\n");
    return ok ? true : harness_fail(error);
}

bool callers_havoc_prototypes(const char **error)
{
    callers_context_t *context = callers_context();
    uint32_t total = context->source_count + context->promise_file_count;
    for (uint32_t file_id = 0U; file_id < total; file_id++) {
        if (!callers_harness_printf("void ctest_callers_havoc_%u(void);\n", file_id)) {
            return harness_fail(error);
        }
    }
    return true;
}

bool callers_havoc_calls(const char **error)
{
    callers_context_t *context = callers_context();
    uint32_t total = context->source_count + context->promise_file_count;
    for (uint32_t file_id = 0U; file_id < total; file_id++) {
        if (!callers_harness_printf("    ctest_callers_havoc_%u();\n", file_id)) {
            return harness_fail(error);
        }
    }
    return true;
}

bool callers_havoc_function(uint32_t file_id, const char **error)
{
    callers_context_t *context = callers_context();
    if (!callers_harness_printf("void ctest_callers_havoc_%u(void) {\n", file_id)) {
        return harness_fail(error);
    }
    for (uint32_t index = 0U; index < context->havoc_object_count; index++) {
        const callers_havoc_object_t *object = &context->havoc_objects[index];
        if (object->file_id != file_id) {
            continue;
        }
        if (!callers_harness_printf("    __CPROVER_havoc_object(&%s);\n", object->name)) {
            return harness_fail(error);
        }
    }
    if (!callers_harness_printf("}\n")) {
        return harness_fail(error);
    }
    return true;
}

static bool append_any_values(const callers_proto_t *proto, const char **error)
{
    for (uint32_t index = 0U; index < proto->param_count; index++) {
        if (!callers_harness_printf("    %s;\n", proto->params[index].type_decl)) {
            return harness_fail(error);
        }
    }
    return true;
}

/* `name(_cg_p0, _cg_p1)`, or with `typed` the same as a declaration. */
static bool append_signature(const char *name, const callers_proto_t *proto, bool typed, const char **error)
{
    bool ok = callers_harness_printf("%s(%s", name, typed && proto->param_count == 0U ? "void" : "");
    for (uint32_t index = 0U; index < proto->param_count; index++) {
        const callers_param_t *param = &proto->params[index];
        ok = ok && callers_harness_printf("%s%s", index == 0U ? "" : ", ", typed ? param->type_decl : param->var_name);
    }
    return (ok && callers_harness_printf(")")) || harness_fail(error);
}

bool callers_make_caller_entry(const char **error)
{
    const callers_caller_t *caller = &callers_context()->caller;
    if (!callers_harness_begin(error) || !begin_entry(error)) {
        return false;
    }
    if (!caller->caller_input_bad && (!append_any_values(&caller->proto, error) ||
        !append_signature(caller->program_name, &caller->proto, false, error) || !callers_harness_printf(";\n"))) {
        return harness_fail(error);
    }
    return callers_harness_printf("}\n") ? append_trap(error) : harness_fail(error);
}

static bool emit_argument(const callers_param_t *param, const callers_bind_arg_t *argument, const char *given, const char **error)
{
    clean_cast_type(param->type_cast, g_harness_type, CALLERS_DECL_TEXT);
    g_harness_cast[0] = '\0';
    if (argument->kind == CALLERS_BIND_CAST) {
        clean_cast_type(argument->cast_type, g_harness_cast + 1, CALLERS_DECL_TEXT - 2U);
        size_t length = strlen(g_harness_cast + 1);
        g_harness_cast[0] = '(';
        g_harness_cast[length + 1U] = ')';
        g_harness_cast[length + 2U] = '\0';
    }
    bool ok = callers_harness_printf("    %s.%s = %s;\n    _cg_ok = _cg_ok && ((%s)%s%s.%s == %s);\n", given, argument->member,
                                     param->var_name, g_harness_type, g_harness_cast, given, argument->member, param->var_name);
    return ok ? true : harness_fail(error);
}

/* `_cg_ok`: whether these arguments meet what the promise requires. A caller's own promise and a call ask the same question in the same words. */
static bool emit_question(const callers_promise_t *promise, const char *given, const char **error)
{
    bool ok = callers_harness_printf("    struct %s_given %s;\n    _Bool _cg_ok = 1;\n", promise->name, given);
    for (uint32_t index = 0U; ok && index < promise->binding.arg_count; index++) {
        ok = emit_argument(&promise->proto.params[index], &promise->binding.args[index], given, error);
    }
    ok = ok && callers_harness_printf("    _cg_ok = _cg_ok && %s_requires(&%s);\n", promise->name, given);
    return ok ? true : harness_fail(error);
}

bool callers_make_own_entry(const callers_promise_t *promise, const char **error)
{
    if (!callers_harness_printf("extern %s ", promise->proto.return_type) ||
        !append_signature(promise->original_name, &promise->proto, true, error) || !callers_harness_printf(";\n") ||
        !begin_entry(error) || !append_any_values(&promise->proto, error) || !emit_question(promise, "_cg_own", error) ||
        !callers_harness_printf("    __CPROVER_assume(_cg_ok);\n    ") ||
        !append_signature(promise->original_name, &promise->proto, false, error) || !callers_harness_printf(";\n}\n")) {
        return harness_fail(error);
    }
    return append_trap(error);
}

static bool emit_return(const callers_promise_t *promise, const char **error)
{
    if (promise->proto.returns_void) {
        return true;
    }
    bool ok = callers_harness_printf("    %s _cg_return;\n    return _cg_return;\n", promise->proto.return_type);
    return ok ? true : harness_fail(error);
}

static bool emit_stub_body(const callers_promise_t *promise, const char **error)
{
    if (promise->binding.valid && (!emit_question(promise, "given", error) ||
        !callers_harness_printf("    __CPROVER_assert(_cg_ok, \"ctest_callers_requires_%s\");\n", promise->name))) {
        return harness_fail(error);
    }
    return callers_havoc_calls(error) && emit_return(promise, error);
}

bool callers_make_stub(const callers_promise_t *promise, const char **error)
{
    if (!callers_harness_printf("%s ", promise->proto.return_type) ||
        !append_signature(promise->name, &promise->proto, true, error) || !callers_harness_printf(" {\n") ||
        !emit_stub_body(promise, error) || !callers_harness_printf("}\n")) {
        return harness_fail(error);
    }
    return true;
}
