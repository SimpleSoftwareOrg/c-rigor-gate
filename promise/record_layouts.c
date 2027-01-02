#include "record_layouts.h"

#include "compiler_numbers.h"
#include "objects.h"
#include "text_patch.h"
#include "tree.h"
#include "tree_json.h"

#include <stdio.h>
#include <string.h>

enum { LAYOUTS_MAX = 1U << 15, NUMBERS_MAX = 1U << 17, TEXT_MAX = 1U << 20, NAME_MAX = 512, LOST_MAX = 1U << 12, DEPTH_MAX = 16 };

/* `place`: where the struct `record` has its name. `first` and `count`: its numbers. */
typedef struct {
    uint32_t record;
    uint32_t place;
    uint32_t first;
    uint32_t count;
} layout_t;

/* What is asked, as a text of the tree, and the number of the question. */
typedef struct {
    uint32_t words;
    uint32_t question;
} number_t;

static layout_t g_layouts[LAYOUTS_MAX];
static uint32_t g_layout_count;
static number_t g_numbers[NUMBERS_MAX];
static uint32_t g_number_count;
static uint32_t g_lost[LOST_MAX];
static uint32_t g_lost_count;
static char g_text[TEXT_MAX];
/* The way from the struct to the member that is asked for: each step adds its part behind `used`. */
static char g_path[NAME_MAX];
/* The struct that is asked for, as a text, and the place where that text means it. */
static char g_name[NAME_MAX];
static uint32_t g_place;
static const char *g_error;

static bool fail(const char *message)
{
    g_error = g_error != NULL ? g_error : message;
    return false;
}

static bool nameless(const tree_node_t *item)
{
    const char *type = tree_name(item->text);
    return strstr(type, "(unnamed") != NULL || strstr(type, "(anonymous") != NULL;
}

static bool complete(uint32_t record)
{
    for (uint32_t part = tree_node(record)->first; part != TREE_NONE; part = tree_node(part)->next) {
        if (tree_node(part)->kind == TREE_FIELD) {
            return true;
        }
    }
    return false;
}

static bool ask(const char *words)
{
    number_t number = {tree_add_name(words, strlen(words)), TREE_NONE};
    if (number.words == TREE_NONE || g_number_count >= (uint32_t)NUMBERS_MAX) {
        return fail("the structs of a text have too many members");
    }
    compiler_question_t question = {g_place, words, strlen(words)};
    if (!compiler_numbers_ask(&question, &number.question, &g_error)) {
        return false;
    }
    g_numbers[g_number_count++] = number;
    return true;
}

static bool ask_members(uint32_t record, size_t used, uint32_t depth);

static bool ask_offset(void)
{
    static char words[NAME_MAX * 2];
    int length = snprintf(words, sizeof words, "__builtin_offsetof(%s, %s)", g_name, g_path);
    return length > 0 && (size_t)length < sizeof words ? ask(words) : fail("the name of a member is too long");
}

static bool add_step(size_t *used, const char *step)
{
    int length = snprintf(g_path + *used, sizeof g_path - *used, "%s", step);
    if (length < 0 || (size_t)length >= sizeof g_path - *used) {
        return fail("the name of a member is too long");
    }
    *used += (size_t)length;
    return true;
}

static bool lose(uint32_t record)
{
    if (g_lost_count >= (uint32_t)LOST_MAX) {
        return fail("too many structs without a name");
    }
    g_lost[g_lost_count++] = record;
    return true;
}

/* A member whose struct has no name: `outer.inner`, and `outer[0].inner` in an array. Behind a pointer it has no place in the outer struct, so its
 * members are not compared. */
static bool ask_member(uint32_t inner, uint32_t field, size_t used, uint32_t depth)
{
    const tree_node_t *item = tree_node(field);
    if (!add_step(&used, tree_name(item->name)) || ((item->flags & TREE_BITS) == 0U && !ask_offset())) {
        return false;
    }
    if (inner == TREE_NONE || !nameless(item)) {
        return true;
    }
    if (strchr(tree_name(item->text), '*') != NULL) {
        return lose(inner);
    }
    for (const char *sign = strchr(tree_name(item->text), '['); sign != NULL; sign = strchr(sign + 1, '[')) {
        if (!add_step(&used, "[0]")) {
            return false;
        }
    }
    return add_step(&used, ".") && ask_members(inner, used, depth + 1U);
}

static bool ask_members(uint32_t record, size_t used, uint32_t depth)
{
    uint32_t inner = TREE_NONE;
    if (depth > (uint32_t)DEPTH_MAX) {
        return fail("structs are nested too deeply");
    }
    for (uint32_t part = tree_node(record)->first; part != TREE_NONE; part = tree_node(part)->next) {
        const tree_node_t *item = tree_node(part);
        if (item->kind == TREE_RECORD && item->name == TREE_NONE) {
            inner = part;
        } else if (item->kind == TREE_FIELD && item->name != TREE_NONE) {
            if (!ask_member(inner, part, used, depth)) {
                return false;
            }
        } else if (item->kind == TREE_FIELD && inner != TREE_NONE && !ask_members(inner, used, depth + 1U)) {
            return false;
        }
    }
    return true;
}

static bool ask_layout(uint32_t record)
{
    static char words[NAME_MAX * 2];
    if (g_layout_count >= (uint32_t)LAYOUTS_MAX) {
        return fail("a text has too many structs");
    }
    layout_t layout = {record, g_place, g_number_count, 0U};
    (void)snprintf(words, sizeof words, "sizeof(%s)", g_name);
    bool asked = ask(words);
    (void)snprintf(words, sizeof words, "_Alignof(%s)", g_name);
    asked = asked && ask(words) && ask_members(record, 0U, 0U);
    layout.count = g_number_count - layout.first;
    g_layouts[g_layout_count++] = layout;
    return asked;
}

/* `typedef struct { ... } pair_t;` and `static struct { ... } pair;` stand right behind their struct. */
static bool name_of(uint32_t record, char *name, size_t capacity)
{
    const tree_node_t *item = tree_node(record);
    int length = -1;
    uint32_t next = item->next;
    if (item->name != TREE_NONE) {
        length = snprintf(name, capacity, "%s %s", (item->flags & TREE_UNION) != 0U ? "union" : "struct", tree_name(item->name));
    } else if (next != TREE_NONE && (tree_node(next)->flags & TREE_TYPEDEF) != 0U && tree_node(next)->ref == record &&
               strpbrk(tree_name(tree_node(next)->text), "*[(") == NULL) {
        length = snprintf(name, capacity, "%s", tree_name(tree_node(next)->name));
    } else if (next != TREE_NONE && tree_node(next)->kind == TREE_VARIABLE && nameless(tree_node(next)) &&
               strchr(tree_name(tree_node(next)->text), '*') == NULL) {
        bool row = strchr(tree_name(tree_node(next)->text), '[') != NULL;
        length = snprintf(name, capacity, "__typeof__(%s%s)", tree_name(tree_node(next)->name), row ? "[0]" : "");
    }
    return length > 0 && (size_t)length < capacity;
}

/* A struct of a whole file has its name at the end of the text, one of a block right behind its statement. */
static bool place_after(uint32_t record, size_t length)
{
    const tree_node_t *item = tree_node(record);
    g_place = (uint32_t)length;
    if ((item->flags & TREE_FILE_SCOPE) != 0U) {
        return true;
    }
    uint32_t statement = item->parent;
    g_place = tree_node(statement)->end;
    return strcmp(tree_name(tree_node(statement)->word), "DeclStmt") == 0 && tree_node(tree_node(statement)->parent)->kind == TREE_BLOCK;
}

/* A struct without a name inside of another one counts with that one. */
static bool counts(uint32_t node)
{
    const tree_node_t *item = tree_node(node);
    bool inside = item->parent != TREE_NONE && tree_node(item->parent)->kind == TREE_RECORD;
    return item->kind == TREE_RECORD && complete(node) && !(inside && item->name == TREE_NONE) && tree_in_product(node);
}

/* A struct with a name inside of another one has the scope of the outer one. */
static uint32_t outermost(uint32_t record)
{
    while (tree_node(tree_node(record)->parent)->kind == TREE_RECORD) {
        record = tree_node(record)->parent;
    }
    return record;
}

static bool ask_unit(uint32_t unit, size_t length)
{
    for (uint32_t node = tree_unit(unit)->first; node < tree_unit_end(unit); node++) {
        if (!counts(node)) {
            continue;
        }
        bool named = name_of(node, g_name, sizeof g_name) && place_after(outermost(node), length);
        if (named ? !ask_layout(node) : !lose(node)) {
            return false;
        }
    }
    return true;
}

static bool put(size_t *length, const char *text)
{
    size_t count = strlen(text);
    if (count >= sizeof g_text - *length) {
        return fail("the numbers of a struct are too long a text");
    }
    memcpy(g_text + *length, text, count + 1U);
    *length += count;
    return true;
}

static bool mark_layout(uint32_t unit, const layout_t *layout)
{
    size_t length = 0U;
    bool written = put(&length, " _Static_assert(1");
    for (uint32_t index = layout->first; written && index < layout->first + layout->count; index++) {
        char value[48];
        long number = 0;
        if (!compiler_number(g_numbers[index].question, &number)) {
            return lose(layout->record);
        }
        (void)snprintf(value, sizeof value, " == %ldUL", number);
        written = put(&length, " && ") && put(&length, tree_name(g_numbers[index].words)) && put(&length, value);
    }
    if (!written || !put(&length, ", \"\"); ")) {
        return false;
    }
    uint32_t text = tree_add_name(g_text, length);
    text_change_t change = {unit, layout->place, tree_name(text), "", 0U, 0U, 0U, false};
    return text == TREE_NONE ? fail("the syntax tree has too many names") : text_patch_open(&change, &g_error);
}

static bool mark_unit(const promise_opts_t *opts, uint32_t unit)
{
    const char *text = NULL;
    size_t length = 0U;
    g_layout_count = 0U;
    g_number_count = 0U;
    if (!tree_text(unit, &text, &length)) {
        return fail("cannot read the structs of a text");
    }
    if (!ask_unit(unit, length) || !compiler_numbers_read(opts, unit, &g_error)) {
        return false;
    }
    for (uint32_t index = 0U; index < g_layout_count; index++) {
        if (!mark_layout(unit, &g_layouts[index])) {
            return false;
        }
    }
    return true;
}

bool record_layouts_mark(const promise_opts_t *opts, const char **error)
{
    g_error = NULL;
    g_lost_count = 0U;
    for (uint32_t unit = 0U; unit < tree_unit_count(); unit++) {
        if (!mark_unit(opts, unit)) {
            *error = g_error;
            return false;
        }
    }
    return true;
}

void record_layouts_check(record_layouts_report_t report)
{
    for (uint32_t index = 0U; index < g_lost_count; index++) {
        report(g_lost[index], REFUSE_UNSEEN_NUMBER, "");
    }
}
