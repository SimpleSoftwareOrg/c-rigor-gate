#include "runner_names.h"

#include "guard.h"
#include "limits.h"
#include "source_lex.h"

#include <stdio.h>
#include <string.h>

enum { SHOWN_MAX = 80 };

static char g_error[PROMISE_PATH_MAX + 256U];

static bool begins_with_one(const char *name, size_t length, const char *const *words, size_t count)
{
    for (size_t index = 0U; index < count; index++) {
        size_t size = strlen(words[index]);
        if (length >= size && memcmp(name, words[index], size) == 0) {
            return true;
        }
    }
    return false;
}

static bool own_name(const src_lex_t *lex, const src_tok_t *token)
{
    static const char *const names[] = {
        "ctest_value_", "ctest_offset_", "ctest_text_end", "ctest_callers_", "ctest_original_", "ctest_prove_", "ctest_meets_", "ctest_cmp_",
        "__gate_", "_cg_"
    };
    return token->kind == SRC_TOK_IDENT && begins_with_one(lex->text + token->off, token->len, names, sizeof names / sizeof names[0]);
}

static bool own_file(const char *path)
{
    static const char *const files[] = {PROMISE_HARNESS_FILE, "ctest_text_end", "ctest_offsets", "<builtin-"};
    return begins_with_one(path, strlen(path), files, sizeof files / sizeof files[0]);
}

static bool refuse(const char *what, size_t length, const src_tok_t *token, const char **error)
{
    int shown = length < (size_t)SHOWN_MAX ? (int)length : SHOWN_MAX;
    (void)snprintf(g_error, sizeof g_error, "%s:%u: %.*s belongs to the runner", src_lex_file(token->file_id), token->line, shown, what);
    *error = g_error;
    return false;
}

bool runner_names_free(const char *text, size_t length, const char *shown_path, const char **error)
{
    src_lex_t lex;
    src_tok_t token;
    src_lex_init(&lex, text, length, shown_path);
    while (src_lex_next(&lex, &token)) {
        const char *file = src_lex_file(token.file_id);
        if (token.kind == SRC_TOK_EOF) {
            return true;
        }
        if (own_name(&lex, &token)) {
            return refuse(text + token.off, token.len, &token, error);
        }
        if (own_file(file)) {
            return refuse(file, strlen(file), &token, error);
        }
    }
    *error = lex.error;
    return false;
}
