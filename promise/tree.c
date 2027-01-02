#include "tree.h"

#include "guard.h"
#include "offset_values.h"
#include "runner_names.h"
#include "source_lex.h"
#include "system_regions.h"
#include "tree_json.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>

enum { TREE_NODES_MAX = 1U << 22, NAME_BYTES_MAX = 1U << 24, NAME_SLOTS = 1U << 20, UNITS_MAX = PROMISE_UNITS_MAX };

static tree_node_t g_nodes[TREE_NODES_MAX];
static uint32_t g_node_count;
static char g_names[NAME_BYTES_MAX];
static uint32_t g_name_bytes;
static uint32_t g_name_slots[NAME_SLOTS];
static uint32_t g_name_count;
static tree_unit_t g_units[UNITS_MAX];
static uint32_t g_unit_count;
static char g_text[PROMISE_INPUT_LIMIT_BYTES];
static char g_stderr[PROMISE_STDERR_LIMIT_BYTES];
static char g_error[PROMISE_PATH_MAX + 128U];
/* The compiler ran to its end and found an error in the text. */
static bool g_unreadable;

void tree_reset(void)
{
    g_node_count = 0U;
    g_name_bytes = 1U;
    g_name_count = 0U;
    g_unit_count = 0U;
    memset(g_name_slots, 0, sizeof g_name_slots);
}

uint32_t tree_unit_count(void)
{
    return g_unit_count;
}

const tree_unit_t *tree_unit(uint32_t index)
{
    return &g_units[index];
}

uint32_t tree_unit_of(uint32_t node)
{
    uint32_t unit = 0U;
    while (unit + 1U < g_unit_count && g_units[unit + 1U].first <= node) {
        unit++;
    }
    return unit;
}

uint32_t tree_unit_end(uint32_t unit)
{
    return unit + 1U < g_unit_count ? g_units[unit + 1U].first : g_node_count;
}

tree_node_t *tree_node(uint32_t index)
{
    return &g_nodes[index];
}

uint32_t tree_node_count(void)
{
    return g_node_count;
}

const char *tree_name(uint32_t name)
{
    return name == TREE_NONE ? "" : g_names + name;
}

uint32_t tree_add_node(uint32_t parent, uint32_t *last)
{
    if (g_node_count >= (uint32_t)TREE_NODES_MAX) {
        return TREE_NONE;
    }
    static const tree_node_t fresh = {
        .name = TREE_NONE, .text = TREE_NONE, .ref = TREE_NONE, .word = TREE_NONE, .act = TREE_NONE, .odd = TREE_NONE, .first = TREE_NONE, .next = TREE_NONE
    };
    uint32_t index = g_node_count++;
    g_nodes[index] = fresh;
    g_nodes[index].parent = parent;
    if (*last != TREE_NONE) {
        g_nodes[*last].next = index;
    } else if (parent != TREE_NONE) {
        g_nodes[parent].first = index;
    }
    *last = index;
    return index;
}

static uint32_t *name_slot(const char *text, size_t length)
{
    uint32_t hash = 2166136261U;
    for (size_t pos = 0U; pos < length; pos++) {
        hash = (hash ^ (uint32_t)(unsigned char)text[pos]) * 16777619U;
    }
    uint32_t slot = hash & ((uint32_t)NAME_SLOTS - 1U);
    while (g_name_slots[slot] != 0U) {
        const char *known = g_names + g_name_slots[slot];
        if (strlen(known) == length && memcmp(known, text, length) == 0) {
            break;
        }
        slot = (slot + 1U) & ((uint32_t)NAME_SLOTS - 1U);
    }
    return &g_name_slots[slot];
}

uint32_t tree_name_find_part(const char *text, size_t length)
{
    uint32_t known = *name_slot(text, length);
    return known != 0U ? known : TREE_NONE;
}

uint32_t tree_name_find(const char *text)
{
    return tree_name_find_part(text, strlen(text));
}

uint32_t tree_add_name(const char *text, size_t length)
{
    uint32_t *slot = name_slot(text, length);
    if (*slot != 0U) {
        return *slot;
    }
    if (g_name_count * 2U >= (uint32_t)NAME_SLOTS || (size_t)g_name_bytes + length + 1U > (size_t)NAME_BYTES_MAX) {
        return TREE_NONE;
    }
    *slot = g_name_bytes;
    memcpy(g_names + g_name_bytes, text, length);
    g_names[g_name_bytes + length] = '\0';
    g_name_bytes += (uint32_t)length + 1U;
    g_name_count++;
    return *slot;
}

bool tree_in_product(uint32_t node)
{
    while ((g_nodes[node].flags & TREE_FILE_SCOPE) == 0U && g_nodes[node].parent != TREE_NONE) {
        node = g_nodes[node].parent;
    }
    return (g_nodes[node].flags & TREE_USER) != 0U;
}

static bool read_text(const char *path, size_t *length)
{
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return false;
    }
    *length = fread(g_text, 1U, sizeof g_text, file);
    bool valid = ferror(file) == 0 && fgetc(file) == EOF;
    system_regions_settle(g_text, *length);
    return fclose(file) == 0 && valid;
}

/* A declaration is the user's when its first word is. `typedef struct { ... } pair_t` comes after the struct and begins before it: the two
 * are one declaration. */
static bool mark_user(const tree_unit_t *unit, const char **error)
{
    size_t length = 0U;
    if (!read_text(unit->path, &length)) {
        *error = "cannot read the text of a syntax tree again";
        return false;
    }
    src_lex_t lex;
    src_tok_t token;
    memset(&token, 0, sizeof token);
    src_lex_init(&lex, g_text, length, unit->shown_path);
    bool user = false;
    for (uint32_t index = g_nodes[unit->first].first; index != TREE_NONE; index = g_nodes[index].next) {
        while (token.kind != SRC_TOK_EOF && token.off + token.len <= g_nodes[index].offset) {
            if (!src_lex_next(&lex, &token)) {
                *error = lex.error != NULL ? lex.error : "cannot read the text of a syntax tree again";
                return false;
            }
        }
        bool same = token.kind != SRC_TOK_EOF && token.off > g_nodes[index].offset && g_nodes[index].end > token.off;
        user = (g_nodes[index].flags & TREE_NOWHERE) == 0U &&
               ((same && user) || (token.kind != SRC_TOK_EOF && token.kind != SRC_TOK_DIRECTIVE &&
                                   token.off <= g_nodes[index].offset && token.len > 0U));
        g_nodes[index].flags |= user ? TREE_USER | TREE_FILE_SCOPE : TREE_FILE_SCOPE;
    }
    return true;
}

/* `wanted`: only declarations with this word in their name, or NULL for all. */
typedef struct {
    const char *path;
    const char *wanted;
} reading_t;

static bool run_compiler(const promise_opts_t *opts, const reading_t *reading, size_t *length, const char **error)
{
    char *argv[] = {
        (char *)opts->cpp_path, (char *)"--target=x86_64-unknown-linux-gnu", (char *)"-std=c17", (char *)"-w",
        (char *)"-Wno-implicit-function-declaration",
        (char *)"-fsyntax-only", (char *)"-Xclang", (char *)"-ast-dump=json", (char *)"-x", (char *)"cpp-output",
        (char *)reading->path, reading->wanted == NULL ? NULL : (char *)"-Xclang", (char *)reading->wanted, NULL
    };
    int exit_code = -1;
    promise_call_status_t status = promise_cbmc_run_args(opts->cpp_path, argv, opts->cbmc_env, &exit_code, length, true,
                                                         error, g_stderr, sizeof g_stderr);
    g_unreadable = status == PROMISE_CALL_OK && exit_code == 1;
    if (status != PROMISE_CALL_OK || exit_code != 0) {
        (void)snprintf(g_error, sizeof g_error, "the compiler cannot read %s: %.80s", reading->path,
                       status != PROMISE_CALL_OK && *error != NULL ? *error : g_stderr);
        *error = g_error;
        return false;
    }
    return true;
}

/* One more try without the questions about offsetof, when the compiler cannot read them. */
static bool read_once(const promise_opts_t *opts, tree_question_t *question, const char *wanted, const char **error)
{
    static char path[PROMISE_PATH_MAX];
    reading_t reading = {path, wanted};
    g_unreadable = false;
    if (!promise_write_temp_file(question->text, question->length, path, error)) {
        return false;
    }
    bool read = run_compiler(opts, &reading, &question->answered, error);
    (void)unlink(path);
    return read;
}

/* The text says nothing in the name of the runner, and calls no file of a product a header of the system. */
static bool own_words_only(size_t length, const char *shown_path, const char **error)
{
    const char *claimed = system_regions_claimed();
    if (claimed != NULL) {
        (void)snprintf(g_error, sizeof g_error, "%s is no header of the system, and its text says so: take out #pragma GCC system_header", claimed);
        *error = g_error;
        return false;
    }
    return runner_names_free(g_text, length, shown_path, error);
}

/* A question that the compiler cannot read takes the others with it: then the text is read without any. */
static bool read_answers(const promise_opts_t *opts, const tree_input_t *input, size_t *length, const char **error)
{
    asked_text_t text = {g_text, 0U, sizeof g_text};
    *error = "cannot read a text for its syntax tree";
    if (!read_text(input->path, &text.length) || !own_words_only(text.length, input->shown_path, error)) {
        return false;
    }
    size_t before = text.length;
    if (!offset_values_ask(g_unit_count, &text, error)) {
        return false;
    }
    tree_question_t question = {g_text, text.length, false, 0U};
    if (text.length > before && read_once(opts, &question, NULL, error)) {
        *length = question.answered;
        return true;
    }
    offset_values_forget(g_unit_count);
    *error = NULL;
    reading_t reading = {input->path, NULL};
    return run_compiler(opts, &reading, length, error);
}

bool tree_read_again(const promise_opts_t *opts, tree_question_t *question, const char **error)
{
    question->read = read_once(opts, question, "-ast-dump-filter=ctest_value_", error);
    return question->read || g_unreadable;
}

bool tree_load(const promise_opts_t *opts, const tree_input_t *input, const char **error)
{
    if (g_unit_count >= UNITS_MAX) {
        *error = "too many files for the syntax trees";
        return false;
    }
    tree_unit_t *unit = &g_units[g_unit_count];
    unit->path = input->path;
    unit->shown_path = input->shown_path;
    size_t length = 0U;
    if (!read_answers(opts, input, &length, error) ||
        !tree_json_read(promise_stdout_buf(), length, &unit->first, error) || !mark_user(unit, error)) {
        return false;
    }
    if (!offset_values_read(g_unit_count, unit->first, error)) {
        return false;
    }
    g_unit_count++;
    return true;
}

bool tree_text(uint32_t unit, const char **text, size_t *length)
{
    *text = g_text;
    return read_text(g_units[unit].path, length);
}

bool tree_place(uint32_t unit, uint32_t offset, char *file, size_t cap, uint32_t *line)
{
    size_t length = 0U;
    if (!read_text(g_units[unit].path, &length)) {
        return false;
    }
    src_lex_t lex;
    src_tok_t token;
    src_lex_init(&lex, g_text, length, g_units[unit].shown_path);
    do {
        if (!src_lex_next(&lex, &token)) {
            return false;
        }
    } while (token.kind != SRC_TOK_EOF && token.off + token.len <= offset);
    (void)snprintf(file, cap, "%s", src_lex_file(token.file_id));
    *line = token.line;
    return true;
}
