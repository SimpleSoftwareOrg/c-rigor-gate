/* Which member of `given` each parameter gets, read from NAME_run. The text is compared with a list of what is allowed:
 * one call of NAME, whose result goes to a member of `got` or nowhere, and `(void)name;`. With anything else the function may be
 * called in another way than the promise says, so the promise has no binding. */
#include "callers.h"

#include "source_lex.h"

#include <stdio.h>
#include <string.h>

typedef struct {
    const char *text;
    const callers_tok_t *tokens;
    uint32_t count;
    uint32_t at;
} cursor_t;

static bool is_word(const cursor_t *cursor, uint32_t index, const char *word)
{
    size_t length = strlen(word);
    return index < cursor->count && cursor->tokens[index].len == length &&
           memcmp(cursor->text + cursor->tokens[index].off, word, length) == 0;
}

static bool take_words(cursor_t *cursor, const char *const *words, uint32_t count)
{
    for (uint32_t index = 0U; index < count; index++) {
        if (!is_word(cursor, cursor->at + index, words[index])) {
            return false;
        }
    }
    cursor->at += count;
    return true;
}

static bool take_word(cursor_t *cursor, const char *word)
{
    return take_words(cursor, &word, 1U);
}

static bool take_name(cursor_t *cursor, char *out, size_t cap)
{
    if (cursor->at >= cursor->count || cursor->tokens[cursor->at].kind != (uint8_t)SRC_TOK_IDENT) {
        return false;
    }
    const callers_tok_t *token = &cursor->tokens[cursor->at];
    if (token->len >= cap) {
        return false;
    }
    memcpy(out, cursor->text + token->off, token->len);
    out[token->len] = '\0';
    cursor->at++;
    return true;
}

static bool take_member(cursor_t *cursor, const char *object, char *out, size_t cap)
{
    const char *const arrow[] = {object, "-", ">"};
    return take_words(cursor, arrow, 3U) && take_name(cursor, out, cap);
}

/* `(type)`, where the type is only words. The value is compared again at every call, so a cast that changes it is never `shown`. */
static bool take_cast(cursor_t *cursor, callers_bind_arg_t *argument)
{
    char word[PROMISE_NAME_MAX];
    size_t used = 0U;
    argument->kind = CALLERS_BIND_CAST;
    while (take_name(cursor, word, sizeof word)) {
        int wrote = snprintf(argument->cast_type + used, sizeof argument->cast_type - used, "%s%s", used > 0U ? " " : "", word);
        if (wrote < 0 || (size_t)wrote >= sizeof argument->cast_type - used) {
            return false;
        }
        used += (size_t)wrote;
    }
    return used > 0U && take_word(cursor, ")");
}

static bool is_used(const callers_binding_t *binding, const char *member)
{
    for (uint32_t index = 0U; index < binding->arg_count; index++) {
        if (strcmp(binding->args[index].member, member) == 0) {
            return true;
        }
    }
    return false;
}

static bool take_argument(cursor_t *cursor, callers_binding_t *binding)
{
    if (binding->arg_count >= CALLERS_MAX_PARAMS) {
        return false;
    }
    callers_bind_arg_t *argument = &binding->args[binding->arg_count];
    memset(argument, 0, sizeof *argument);
    argument->kind = CALLERS_BIND_MEMBER;
    if (take_word(cursor, "(") && !take_cast(cursor, argument)) {
        return false;
    }
    if (!take_member(cursor, "given", argument->member, sizeof argument->member) || is_used(binding, argument->member)) {
        return false;
    }
    binding->arg_count++;
    return true;
}

static bool take_arguments(cursor_t *cursor, callers_binding_t *binding)
{
    if (take_word(cursor, ")")) {
        return true;
    }
    do {
        if (!take_argument(cursor, binding)) {
            return false;
        }
    } while (take_word(cursor, ","));
    return take_word(cursor, ")");
}

/* The result goes to a member of `got`, or nowhere. */
static bool take_call(cursor_t *cursor, const char *name, callers_binding_t *binding)
{
    static char member[PROMISE_NAME_MAX];
    if (is_word(cursor, cursor->at, "got") && (!take_member(cursor, "got", member, sizeof member) || !take_word(cursor, "="))) {
        return false;
    }
    const char *const call[] = {name, "("};
    return take_words(cursor, call, 2U) && take_arguments(cursor, binding) && take_word(cursor, ";");
}

static bool take_unused_name(cursor_t *cursor)
{
    char name[PROMISE_NAME_MAX];
    cursor_t ahead = *cursor;
    if (!take_name(&ahead, name, sizeof name) || !take_word(&ahead, ";")) {
        return false;
    }
    *cursor = ahead;
    return true;
}

static bool read_body(cursor_t *cursor, const char *name, callers_binding_t *binding)
{
    static const char *const dropped[] = {"(", "void", ")"};
    uint32_t calls = 0U;
    while (cursor->at < cursor->count) {
        if (take_words(cursor, dropped, 3U) && take_unused_name(cursor)) {
            continue;
        }
        if (calls > 0U || !take_call(cursor, name, binding)) {
            return false;
        }
        calls++;
    }
    return calls == 1U;
}

static bool read_parameters(cursor_t *cursor, const char *name)
{
    static char given[PROMISE_NAME_MAX];
    static char got[PROMISE_NAME_MAX];
    int given_length = snprintf(given, sizeof given, "%s_given", name);
    int got_length = snprintf(got, sizeof got, "%s_got", name);
    if (given_length < 0 || (size_t)given_length >= sizeof given || got_length < 0 || (size_t)got_length >= sizeof got) {
        return false;
    }
    const char *const words[] = {"(", "const", "struct", given, "*", "given", ",", "struct", got, "*", "got", ")"};
    uint32_t count = (uint32_t)(sizeof words / sizeof words[0]);
    cursor->at = cursor->count >= count ? cursor->count - count : 0U;
    return take_words(cursor, words, count) && cursor->at == cursor->count;
}

bool callers_lex_binding(const char *text, size_t length, const char *shown_path, const char *function_name,
                         const callers_proto_t *proto, callers_binding_t *binding, const char **error)
{
    static char run_name[PROMISE_NAME_MAX + 8U];
    bool found = false;
    uint32_t body_start = 0U;
    uint32_t body_count = 0U;
    memset(binding, 0, sizeof *binding);
    (void)snprintf(run_name, sizeof run_name, "%s_run", function_name);
    if (!callers_lex_function(text, length, shown_path, run_name, NULL, &found, &body_start, &body_count, error)) {
        return false;
    }
    if (!found || !proto->valid || proto->bad_params) {
        return true;
    }
    cursor_t header = {text, NULL, 0U, 0U};
    header.tokens = callers_lex_found_header(&header.count);
    cursor_t body = {text, callers_context()->body, body_count, 0U};
    binding->valid = read_parameters(&header, function_name) && read_body(&body, function_name, binding) &&
                     binding->arg_count == proto->param_count;
    return true;
}
