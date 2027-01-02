/* A second count of the uses of promised functions. The lines of the result come from the words of the sources and from the prover's program;
 * the uses here come from the syntax trees of the compiler. A use without a line in the result is an error of the check. */
#include "callers.h"

#include "source_lex.h"
#include "tree.h"

#include <stdio.h>
#include <string.h>

enum { USES_MAX = 1U << 16, FILES_MAX = 1024U };

typedef struct {
    uint32_t promise;
    uint32_t file;
    uint32_t line;
    bool has_line;
} use_t;

/* Reads the places of one unit in the order of its text. */
typedef struct {
    src_lex_t lex;
    src_tok_t token;
    const char *text;
    size_t length;
    uint32_t unit;
} reader_t;

static use_t g_uses[USES_MAX];
static uint32_t g_use_count;
static char g_files[FILES_MAX][PROMISE_PATH_MAX];
static uint32_t g_file_count;
static reader_t g_reader;
static char g_mentions_error[PROMISE_PATH_MAX + PROMISE_NAME_MAX + 64U];

static bool mentions_fail(const char *message, const char **error)
{
    *error = message;
    return false;
}

static uint32_t file_index(const char *name)
{
    for (uint32_t index = 0U; index < g_file_count; index++) {
        if (strcmp(g_files[index], name) == 0) {
            return index;
        }
    }
    return g_file_count;
}

static bool is_internal(uint32_t declaration)
{
    uint32_t unit = tree_unit_of(declaration);
    uint32_t name = tree_node(declaration)->name;
    for (uint32_t node = tree_node(tree_unit(unit)->first)->first; node != TREE_NONE; node = tree_node(node)->next) {
        const tree_node_t *item = tree_node(node);
        if (item->kind == TREE_FUNCTION && item->name == name && (item->flags & TREE_STATIC) != 0U) {
            return true;
        }
    }
    return false;
}

static int promise_of(uint32_t node)
{
    uint32_t declaration = tree_node(node)->kind == TREE_NAME ? tree_node(node)->ref : TREE_NONE;
    if (declaration == TREE_NONE || tree_node(declaration)->kind != TREE_FUNCTION) {
        return -1;
    }
    int promise = callers_promise_named(tree_name(tree_node(declaration)->name));
    return promise >= 0 && !is_internal(declaration) ? promise : -1;
}

static void begin_text(uint32_t unit)
{
    memset(&g_reader.token, 0, sizeof g_reader.token);
    g_reader.unit = unit;
    src_lex_init(&g_reader.lex, g_reader.text, g_reader.length, tree_unit(unit)->shown_path);
}

static bool find_place(uint32_t node, const char **error)
{
    uint32_t unit = tree_unit_of(node);
    size_t offset = (size_t)tree_node(node)->offset;
    if (unit != g_reader.unit && !tree_text(unit, &g_reader.text, &g_reader.length)) {
        return mentions_fail("cannot read a source again", error);
    }
    if (unit != g_reader.unit || g_reader.token.off > offset) {
        begin_text(unit);
    }
    while (g_reader.token.kind == SRC_TOK_EOF || g_reader.token.off + g_reader.token.len <= offset) {
        if (!src_lex_next(&g_reader.lex, &g_reader.token) || g_reader.token.kind == SRC_TOK_EOF) {
            return mentions_fail("a use of a promised function has no place in its source", error);
        }
    }
    return true;
}

static bool add_use(uint32_t node, uint32_t promise, const char **error)
{
    while ((tree_node(node)->flags & TREE_NOWHERE) != 0U && tree_node(node)->parent != TREE_NONE) {
        node = tree_node(node)->parent;
    }
    if (!find_place(node, error)) {
        return false;
    }
    const char *name = src_lex_file(g_reader.token.file_id);
    uint32_t file = file_index(name != NULL ? name : "");
    if (g_use_count >= (uint32_t)USES_MAX || file >= (uint32_t)FILES_MAX) {
        return mentions_fail("too many uses of promised functions in the sources", error);
    }
    if (file == g_file_count) {
        (void)snprintf(g_files[g_file_count++], sizeof g_files[0], "%s", name != NULL ? name : "");
    }
    use_t use = {promise, file, g_reader.token.line, false};
    g_uses[g_use_count++] = use;
    return true;
}

bool callers_mentions_collect(const char **error)
{
    g_use_count = 0U;
    g_file_count = 0U;
    g_reader.unit = TREE_NONE;
    for (uint32_t node = tree_unit_end(callers_context()->promise_file_count - 1U); node < tree_node_count(); node++) {
        int promise = promise_of(node);
        if (promise >= 0 && !add_use(node, (uint32_t)promise, error)) {
            return false;
        }
    }
    return true;
}

void callers_mentions_cover(const callers_call_t *call)
{
    int promise = callers_promise_named(call->callee);
    uint32_t file = file_index(call->file);
    for (uint32_t index = 0U; promise >= 0 && index < g_use_count; index++) {
        use_t *use = &g_uses[index];
        use->has_line = use->has_line || (use->promise == (uint32_t)promise && use->file == file && use->line == call->line);
    }
}

bool callers_mentions_check(const char **error)
{
    for (uint32_t index = 0U; index < g_use_count; index++) {
        const use_t *use = &g_uses[index];
        if (!use->has_line) {
            (void)snprintf(g_mentions_error, sizeof g_mentions_error, "a use of %s has no line in the result: %s:%u",
                           callers_context()->promises[use->promise].name, g_files[use->file], use->line);
            return mentions_fail(g_mentions_error, error);
        }
    }
    return true;
}
