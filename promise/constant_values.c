#include "constant_values.h"

#include "compiler_numbers.h"
#include "objects.h"
#include "refusal.h"
#include "source_lex.h"
#include "text_patch.h"
#include "tree.h"

#include <stdio.h>
#include <string.h>

enum { ASKED_MAX = 1U << 16, BRACKETS_MAX = 1U << 18, DEPTH_MAX = 1024, LOST_MAX = 1U << 14, ENDS = 1U << 21, NUMBER_MAX = 32 };

/* `object`: the place of the first name of an object, or TREE_NONE. `plain`: nothing to work out. `skipped`: an index that the program works out, or a place inside of an offsetof. */
typedef struct {
    uint32_t open;
    uint32_t close;
    uint32_t words;
    uint32_t object;
    bool plain;
    bool skipped;
} bracket_t;

/* The place of an expression whose number the compiler was asked for. */
typedef struct {
    uint32_t from;
    uint32_t end;
    const char *cast;
    uint32_t question;
} asked_t;

typedef struct {
    uint32_t unit;
    uint32_t offset;
    promise_refusal_kind_t kind;
} lost_t;

typedef enum { MEANS_OTHER = 0, MEANS_CONSTANT, MEANS_OBJECT } meaning_t;

/* `before`: the signs of the two words before this one, the newest first, or a space. `measured`: this one is the operand of a sizeof. */
typedef struct {
    src_lex_t lex;
    src_tok_t token;
    uint32_t unit;
    char before[2];
    bool measured;
    uint32_t depth;
    uint32_t rounds;
    uint32_t offsetof_rounds;
} reader_t;

static bracket_t g_brackets[BRACKETS_MAX];
static uint32_t g_bracket_count;
static asked_t g_asked[ASKED_MAX];
static uint32_t g_asked_count;
static uint32_t g_open[DEPTH_MAX];
static size_t g_text_length;
static lost_t g_lost[LOST_MAX];
static uint32_t g_lost_count;
/* The ends of all `place[index]` of one unit, each plus one. */
static uint32_t g_ends[ENDS];

static uint32_t *end_slot(uint32_t end)
{
    uint32_t slot = end * 2654435761U & ((uint32_t)ENDS - 1U);
    while (g_ends[slot] != 0U && g_ends[slot] != end + 1U) {
        slot = (slot + 1U) & ((uint32_t)ENDS - 1U);
    }
    return &g_ends[slot];
}

static bool collect_ends(uint32_t unit)
{
    uint32_t count = 0U;
    memset(g_ends, 0, sizeof g_ends);
    for (uint32_t node = tree_unit(unit)->first; node < tree_unit_end(unit); node++) {
        if (tree_node(node)->kind == TREE_SUBSCRIPT) {
            *end_slot(tree_node(node)->end) = tree_node(node)->end + 1U;
            count++;
        }
    }
    return count * 2U < (uint32_t)ENDS;
}

static bool sign(const reader_t *reader, const char *word)
{
    return src_lex_tok_equals(&reader->lex, &reader->token, word);
}

static bool lose(const lost_t *lost, const char **error)
{
    if (g_lost_count >= (uint32_t)LOST_MAX) {
        *error = "too many constants without a number";
        return false;
    }
    g_lost[g_lost_count++] = *lost;
    return true;
}

static bool object(uint32_t node)
{
    return tree_node(node)->kind == TREE_VARIABLE || tree_node(node)->kind == TREE_PARAMETER;
}

/* A name that is an object somewhere in the text counts as one everywhere. For the prover itself an object in an enum constant, a label or an
 * alignment is an error, and only the size of an array may hold one. */
static meaning_t meaning(const reader_t *reader)
{
    meaning_t found = MEANS_OTHER;
    uint32_t name = tree_name_find_part(reader->lex.text + reader->token.off, reader->token.len);
    for (uint32_t node = tree_unit(reader->unit)->first; name != TREE_NONE && node < tree_unit_end(reader->unit); node++) {
        if (tree_node(node)->name == name && object(node)) {
            return MEANS_OBJECT;
        }
        if (tree_node(node)->name == name && strcmp(tree_name(tree_node(node)->word), "EnumConstantDecl") == 0) {
            found = MEANS_CONSTANT;
        }
    }
    return found;
}

/* `.cells`, `->cells`, `struct cells` and the members of an offsetof are no objects. */
static bool other_name(const reader_t *reader)
{
    bool member = reader->before[0] == '.' || (reader->before[0] == '>' && reader->before[1] == '-');
    return member || reader->before[0] == 's' || reader->offsetof_rounds > 0U;
}

/* One word between two brackets is plain when it is a whole number, a character or an enum constant. */
static void count_word(const reader_t *reader)
{
    bracket_t *bracket = &g_brackets[g_open[reader->depth - 1U]];
    bool number = reader->token.kind == SRC_TOK_NUMBER && memchr(reader->lex.text + reader->token.off, '.', reader->token.len) == NULL;
    meaning_t means = reader->token.kind == SRC_TOK_IDENT && !other_name(reader) ? meaning(reader) : MEANS_OTHER;
    if (means == MEANS_OBJECT && !reader->measured && bracket->object == TREE_NONE) {
        bracket->object = (uint32_t)reader->token.off;
    }
    bracket->words++;
    bracket->plain = bracket->words == 1U && (number || reader->token.kind == SRC_TOK_CHAR || means == MEANS_CONSTANT);
}

/* `sizeof cells`, `sizeof(cells[0])` and `sizeof *cells` ask for a type, and read no object. */
static void leave_word(reader_t *reader)
{
    bool record = sign(reader, "struct") || sign(reader, "union") || sign(reader, "enum");
    bool goes_on = sign(reader, "(") || sign(reader, "*");
    reader->measured = sign(reader, "sizeof") || (reader->measured && goes_on);
    reader->before[1] = reader->before[0];
    reader->before[0] = record ? 's' : reader->token.kind == SRC_TOK_PUNCT ? reader->lex.text[reader->token.off] : ' ';
}

static bool open_bracket(reader_t *reader, const char **error)
{
    if (g_bracket_count >= (uint32_t)BRACKETS_MAX || reader->depth >= (uint32_t)DEPTH_MAX) {
        *error = "a text has too many brackets";
        return false;
    }
    bracket_t bracket = {(uint32_t)reader->token.off, 0U, 0U, TREE_NONE, true, reader->offsetof_rounds > 0U};
    g_open[reader->depth++] = g_bracket_count;
    g_brackets[g_bracket_count++] = bracket;
    return true;
}

static bool close_bracket(reader_t *reader, const char **error)
{
    bracket_t *bracket = &g_brackets[g_open[--reader->depth]];
    bracket->close = (uint32_t)reader->token.off;
    bracket->skipped = bracket->skipped || *end_slot(bracket->close + 1U) != 0U;
    if (bracket->skipped || bracket->object == TREE_NONE) {
        return true;
    }
    lost_t lost = {reader->unit, bracket->object, REFUSE_OBJECT_NUMBER};
    bracket->skipped = true;
    return lose(&lost, error);
}

static void count_rounds(reader_t *reader)
{
    if (sign(reader, "__builtin_offsetof")) {
        reader->offsetof_rounds = reader->rounds + 1U;
    } else if (sign(reader, "(")) {
        reader->rounds++;
    } else if (sign(reader, ")")) {
        reader->offsetof_rounds = reader->rounds == reader->offsetof_rounds ? 0U : reader->offsetof_rounds;
        reader->rounds -= reader->rounds > 0U ? 1U : 0U;
    }
}

static bool read_brackets(uint32_t unit, const char *text, size_t length, const char **error)
{
    static reader_t reader;
    memset(&reader, 0, sizeof reader);
    reader.unit = unit;
    src_lex_init(&reader.lex, text, length, tree_unit(unit)->shown_path);
    while (src_lex_next(&reader.lex, &reader.token) && reader.token.kind != SRC_TOK_EOF) {
        count_rounds(&reader);
        bool closes = reader.depth > 0U && sign(&reader, "]");
        if (closes && !close_bracket(&reader, error)) {
            return false;
        }
        if (reader.depth > 0U) {
            count_word(&reader);
        }
        if (!closes && sign(&reader, "[") && !open_bracket(&reader, error)) {
            return false;
        }
        leave_word(&reader);
    }
    *error = reader.lex.error != NULL ? reader.lex.error : reader.depth > 0U ? "a bracket of a text stays open" : NULL;
    return *error == NULL;
}

static bool covers(uint32_t node, uint32_t offset)
{
    const tree_node_t *item = tree_node(node);
    return (item->flags & TREE_NOWHERE) == 0U && item->offset <= offset && offset < item->end;
}

/* `typedef struct { ... } pair_t` is a struct and a typedef: two parts stand around a place inside, and the second one begins earlier. */
static uint32_t first_around(uint32_t parent, uint32_t offset, uint32_t *begin)
{
    uint32_t first = TREE_NONE;
    for (uint32_t part = tree_node(parent)->first; part != TREE_NONE; part = tree_node(part)->next) {
        if (covers(part, offset)) {
            first = first == TREE_NONE ? part : first;
            *begin = tree_node(part)->offset < *begin ? tree_node(part)->offset : *begin;
        }
    }
    return first;
}

/* The begin of the whole declaration around a place, or of its statement when it stands in a block: there every name has the same meaning. */
static uint32_t place_before(uint32_t unit, uint32_t offset)
{
    uint32_t found = TREE_NONE;
    uint32_t parent = tree_unit(unit)->first;
    bool block = true;
    while (parent != TREE_NONE) {
        uint32_t begin = TREE_NONE;
        uint32_t next = first_around(parent, offset, &begin);
        found = next != TREE_NONE && block ? begin : found;
        parent = next;
        block = next != TREE_NONE && tree_node(next)->kind == TREE_BLOCK;
    }
    return found;
}

/* The value of an enum constant, of a case label or of an alignment, when it is more than one number. The compiler may change its type.
 * Behind the text stand the questions of offset_values.h, which have a check of their own. */
static bool shown_constant(uint32_t node)
{
    const tree_node_t *item = tree_node(node);
    if ((item->flags & TREE_FIXED) == 0U || item->parent == TREE_NONE || item->offset >= g_text_length) {
        return false;
    }
    uint32_t around = item->parent;
    while (tree_node(around)->kind == TREE_CAST && (tree_node(around)->flags & TREE_IMPLICIT) != 0U && tree_node(around)->parent != TREE_NONE) {
        around = tree_node(around)->parent;
    }
    const char *parent = tree_name(tree_node(around)->word);
    bool place = strcmp(parent, "EnumConstantDecl") == 0 || strcmp(parent, "CaseStmt") == 0 || strcmp(parent, "AlignedAttr") == 0;
    uint32_t inner = tree_skip_parens(node);
    return place && inner != TREE_NONE && tree_node(inner)->kind != TREE_LITERAL;
}

static bool frame(uint32_t unit, const asked_t *asked, const char *value, const char **error)
{
    text_change_t before = {unit, asked->from, "", "", 0U, 0U, 0U, false};
    text_change_t after = {unit, asked->end, "", "", 0U, 0U, 0U, false};
    if (!compiler_number_frame(asked->cast, value, &before.before, &after.before)) {
        *error = "the syntax tree has too many names";
        return false;
    }
    return text_patch_open(&before, error) && text_patch_close(&after, error);
}

static const char *cast_of(uint32_t node)
{
    uint8_t type = tree_node(node)->type;
    return type == TYPE_UNSIGNED ? "unsigned int" : type == TYPE_WIDE ? "long" : "int";
}

/* The tree has no value for a label that the compiler gives another type, as in a switch over a byte. */
static bool shows_value(const tree_node_t *item)
{
    const char *value = tree_name(item->act);
    value += value[0] == '-' ? 1U : 0U;
    size_t digits = strspn(value, "0123456789");
    return digits != 0U && value[digits] == '\0';
}

static bool mark_shown(uint32_t unit, const char **error)
{
    for (uint32_t node = tree_unit(unit)->first; node < tree_unit_end(unit); node++) {
        const tree_node_t *item = tree_node(node);
        if (!shown_constant(node)) {
            continue;
        }
        asked_t shown = {item->offset, item->end, cast_of(node), TREE_NONE};
        if (shows_value(item) && !frame(unit, &shown, tree_name(item->act), error)) {
            return false;
        }
    }
    return true;
}

static bool lose_number(uint32_t unit, uint32_t offset, const char **error)
{
    lost_t lost = {unit, offset, REFUSE_UNSEEN_NUMBER};
    return lose(&lost, error);
}

static bool ask(uint32_t unit, const asked_t *wanted, const char **error)
{
    const char *text = NULL;
    size_t length = 0U;
    asked_t asked = *wanted;
    uint32_t place = place_before(unit, asked.from);
    if (place == TREE_NONE || !tree_text(unit, &text, &length)) {
        return lose_number(unit, asked.from, error);
    }
    if (g_asked_count >= (uint32_t)ASKED_MAX) {
        *error = "too many numbers to ask the compiler for";
        return false;
    }
    compiler_question_t question = {place, text + asked.from, asked.end - asked.from};
    if (!compiler_numbers_ask(&question, &asked.question, error)) {
        return false;
    }
    g_asked[g_asked_count++] = asked;
    return true;
}

static bool ask_constants(uint32_t unit, const char **error)
{
    for (uint32_t node = tree_unit(unit)->first; node < tree_unit_end(unit); node++) {
        const tree_node_t *item = tree_node(node);
        if (!shown_constant(node)) {
            continue;
        }
        if ((item->flags & TREE_NOWHERE) != 0U) {
            *error = "a constant has no place in the text";
            return false;
        }
        asked_t wanted = {item->offset, item->end, cast_of(node), TREE_NONE};
        if (!shows_value(item) && !ask(unit, &wanted, error)) {
            return false;
        }
    }
    return true;
}

/* A bracket inside another one counts with it. */
static bool ask_brackets(uint32_t unit, const char **error)
{
    uint32_t end = 0U;
    for (uint32_t index = 0U; index < g_bracket_count; index++) {
        const bracket_t *bracket = &g_brackets[index];
        bool inside = bracket->open < end;
        if (inside || bracket->skipped) {
            continue;
        }
        end = bracket->close;
        asked_t wanted = {bracket->open + 1U, bracket->close, "long", TREE_NONE};
        if (!bracket->plain && !ask(unit, &wanted, error)) {
            return false;
        }
    }
    return true;
}

/* A bracket may stand in a label, and never a label in a bracket: the labels were asked first and come first here. */
static bool mark_asked(uint32_t unit, const char **error)
{
    for (uint32_t index = 0U; index < g_asked_count; index++) {
        const asked_t *asked = &g_asked[index];
        char value[NUMBER_MAX];
        long number = 0;
        if (!compiler_number(asked->question, &number)) {
            if (!lose_number(unit, asked->from, error)) {
                return false;
            }
            continue;
        }
        (void)snprintf(value, sizeof value, "%ld", number);
        if (!frame(unit, asked, value, error)) {
            return false;
        }
    }
    return true;
}

static bool mark_unit(const promise_opts_t *opts, uint32_t unit, const char **error)
{
    const char *text = NULL;
    size_t length = 0U;
    g_bracket_count = 0U;
    g_asked_count = 0U;
    if (!collect_ends(unit) || !tree_text(unit, &text, &length)) {
        *error = "cannot read the constants of a text";
        return false;
    }
    g_text_length = length;
    return read_brackets(unit, text, length, error) && ask_constants(unit, error) && ask_brackets(unit, error) &&
           compiler_numbers_read(opts, unit, error) && mark_shown(unit, error) && mark_asked(unit, error);
}

bool constant_values_mark(const promise_opts_t *opts, const char **error)
{
    g_lost_count = 0U;
    for (uint32_t unit = 0U; unit < tree_unit_count(); unit++) {
        if (!mark_unit(opts, unit, error)) {
            return false;
        }
    }
    return true;
}

void constant_values_check(computed_sizes_report_t report)
{
    for (uint32_t index = 0U; index < g_lost_count && !promise_refusal()->active; index++) {
        report(g_lost[index].unit, g_lost[index].offset, g_lost[index].kind, NULL);
    }
}
