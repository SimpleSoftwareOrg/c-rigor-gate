#include "overrides.h"

#include "guard.h"
#include "source_lex.h"
#include "tree.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct {
    const char *name;
    promise_refusal_kind_t kind;
} warning_t;

static const warning_t g_warnings[] = {{"-Winitializer-overrides]", REFUSE_VALUE_TWICE}, {"-Wmissing-braces]", REFUSE_NO_BRACES}};
static char g_copy[PROMISE_INPUT_LIMIT_BYTES];
static char g_stderr[PROMISE_STDERR_LIMIT_BYTES];
static char g_error[PROMISE_PATH_MAX + 128U];

static bool space(char sign)
{
    return sign == ' ' || (sign >= '\t' && sign <= '\r');
}

/* Three signs that C reads as one: `??=` is `#`. */
static bool has_trigraph(const char *text, size_t length)
{
    for (size_t pos = 0U; pos + 2U < length; pos++) {
        if (text[pos] == '?' && text[pos + 1U] == '?' && text[pos + 2U] != '\0' && strchr("=/'()!<>-", text[pos + 2U]) != NULL) {
            return true;
        }
    }
    return false;
}

/* `#pragma pack(push, 2)`, which decides about sizes and about no warning. */
static bool is_pack(const char *line, size_t length)
{
    static const char begin[] = "#pragma pack(";
    size_t first = sizeof begin - 1U;
    if (length <= first || memcmp(line, begin, first) != 0 || line[length - 1U] != ')') {
        return false;
    }
    for (size_t pos = first; pos + 1U < length; pos++) {
        bool plain = (line[pos] >= 'a' && line[pos] <= 'z') || (line[pos] >= '0' && line[pos] <= '9') || line[pos] == ',' || line[pos] == ' ';
        if (!plain) {
            return false;
        }
    }
    return true;
}

/* The line ends for the compiler where it ends for the runner. */
static bool clear_directive(const char *line, size_t length)
{
    for (size_t pos = 0U; pos < length; pos++) {
        bool joined = line[pos] == '\\' && (pos + 1U >= length || space(line[pos + 1U]));
        bool comment = line[pos] == '/' && pos + 1U < length && line[pos + 1U] == '*';
        if (line[pos] == '\r' || joined || comment) {
            return false;
        }
    }
    return true;
}

/* The compiler reads the same word. A `#` or a `_Pragma` that is left could be a pragma for it. */
static bool clear_word(const src_lex_t *lex, const src_tok_t *token)
{
    const char *word = lex->text + token->off;
    if (token->kind == SRC_TOK_STRING || token->kind == SRC_TOK_CHAR) {
        return memchr(word, '\n', token->len) == NULL && memchr(word, '\r', token->len) == NULL;
    }
    return word[0] != '\\' && word[0] != '#' && !src_lex_tok_equals(lex, token, "%:") && !src_lex_tok_equals(lex, token, "_Pragma");
}

/* Only white space and line markers may stand between two words. */
static bool copy_gap(const char *text, size_t begin, size_t end)
{
    for (size_t pos = begin; pos < end; pos++) {
        const char *stop = text[pos] == '#' ? memchr(text + pos, '\n', end - pos) : NULL;
        size_t length = text[pos] != '#' ? 0U : stop == NULL ? end - pos : (size_t)(stop - (text + pos));
        if (length == 0U ? !space(text[pos]) : !clear_directive(text + pos, length)) {
            return false;
        }
        memset(g_copy + pos, ' ', length);
        pos += length;
        if (pos < end) {
            g_copy[pos] = text[pos] == '\n' ? '\n' : ' ';
        }
    }
    return true;
}

static bool copy_word(const src_lex_t *lex, const src_tok_t *token)
{
    const char *word = lex->text + token->off;
    bool directive = token->kind == SRC_TOK_DIRECTIVE;
    if (directive ? !clear_directive(word, token->len) : !clear_word(lex, token)) {
        return false;
    }
    if (directive && !is_pack(word, token->len)) {
        memset(g_copy + token->off, ' ', token->len);
    } else {
        memcpy(g_copy + token->off, word, token->len);
    }
    return true;
}

/* The words of the text at their own places, without a directive that could change the warning. */
static bool copy_words(const char *text, size_t length)
{
    src_lex_t lex;
    src_tok_t token;
    size_t end = 0U;
    if (length > sizeof g_copy || has_trigraph(text, length)) {
        return false;
    }
    src_lex_init(&lex, text, length, "");
    lex.headers = true;
    while (src_lex_next(&lex, &token)) {
        bool last = token.kind == SRC_TOK_EOF;
        if (!copy_gap(text, end, last ? length : token.off)) {
            return false;
        }
        if (last) {
            return true;
        }
        if (!copy_word(&lex, &token)) {
            return false;
        }
        end = token.off + token.len;
    }
    return false;
}

static uint32_t place_of(uint32_t unit, size_t length, unsigned long line, unsigned long column)
{
    size_t pos = 0U;
    for (unsigned long number = 1UL; number < line && pos < length; pos++) {
        number += g_copy[pos] == '\n' ? 1UL : 0UL;
    }
    size_t offset = pos + column - 1U;
    uint32_t found = tree_unit(unit)->first;
    for (uint32_t node = found; node < tree_unit_end(unit); node++) {
        const tree_node_t *item = tree_node(node);
        if ((item->flags & TREE_NOWHERE) == 0U && item->offset <= offset && offset < item->end) {
            found = node;
        }
    }
    return found;
}

/* `PATH:LINE:COLUMN: `; the place of a member without a name stands only in the second line of the answer. */
static bool read_answer(const char *path, unsigned long *line, unsigned long *column)
{
    const char *place = strstr(g_stderr, path);
    if (place == NULL || place[strlen(path)] != ':') {
        return false;
    }
    char *end = NULL;
    *line = strtoul(place + strlen(path) + 1U, &end, 10);
    *column = *end == ':' ? strtoul(end + 1, &end, 10) : 0UL;
    return *line > 0UL && *column > 0UL && *end == ':';
}

/* The compiler stops at the first one. */
static const warning_t *warning_of_answer(void)
{
    const warning_t *found = NULL;
    for (size_t idx = 0U; idx < sizeof g_warnings / sizeof g_warnings[0]; idx++) {
        if (strstr(g_stderr, g_warnings[idx].name) != NULL) {
            if (found != NULL) {
                return NULL;
            }
            found = &g_warnings[idx];
        }
    }
    return found;
}

static bool ask_compiler(const promise_opts_t *opts, char *path, int *exit_code, const char **error)
{
    char *argv[] = {(char *)opts->cpp_path, (char *)"--target=x86_64-unknown-linux-gnu", (char *)"-std=c17", (char *)"-Wno-everything",
                    (char *)"-Werror=initializer-overrides", (char *)"-Werror=missing-braces", (char *)"-fno-caret-diagnostics", (char *)"-fno-color-diagnostics",
                    (char *)"-ferror-limit=1", (char *)"-fsyntax-only", (char *)"-x", (char *)"cpp-output", path, NULL};
    size_t length = 0U;
    g_stderr[0] = '\0';
    return promise_cbmc_run_args(opts->cpp_path, argv, opts->cbmc_env, exit_code, &length, true, error, g_stderr, sizeof g_stderr) ==
           PROMISE_CALL_OK;
}

static bool not_read(uint32_t unit, const char **error)
{
    (void)snprintf(g_error, sizeof g_error, "the compiler and the runner may read other words in %s: give the text as `clang -E` writes it",
                   tree_unit(unit)->shown_path);
    *error = g_error;
    return false;
}

static bool check_unit(const promise_opts_t *opts, uint32_t unit, overrides_report_t report, const char **error)
{
    static char path[PROMISE_PATH_MAX];
    const char *text = NULL;
    size_t length = 0U;
    int exit_code = -1;
    if (!tree_text(unit, &text, &length) || !copy_words(text, length)) {
        return not_read(unit, error);
    }
    if (!promise_write_temp_file(g_copy, length, path, error)) {
        return false;
    }
    bool asked = ask_compiler(opts, path, &exit_code, error);
    if (unlink(path) != 0 || !asked) {
        *error = *error != NULL ? *error : "cannot ask the compiler about the lists of values";
        return false;
    }
    unsigned long line = 0UL;
    unsigned long column = 0UL;
    if (exit_code == 0) {
        return true;
    }
    const warning_t *warning = warning_of_answer();
    if (warning == NULL || !read_answer(path, &line, &column)) {
        return not_read(unit, error);
    }
    report(place_of(unit, length, line, column), warning->kind, "");
    return true;
}

bool overrides_check(const promise_opts_t *opts, overrides_report_t report, const char **error)
{
    for (uint32_t unit = 0U; unit < tree_unit_count(); unit++) {
        if (!check_unit(opts, unit, report, error)) {
            return false;
        }
    }
    return true;
}
