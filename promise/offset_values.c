#include "offset_values.h"

#include "source_lex.h"
#include "text_patch.h"
#include "tree.h"

#include <stdio.h>
#include <string.h>

enum { QUESTIONS_MAX = 1U << 12, ANSWER_MAX = 72, NUMBER_MAX = 24 };

typedef struct {
    uint32_t unit;
    uint32_t offset;
    uint32_t end;
    uint32_t record;
    uint32_t record_end;
    uint32_t name_at;
    bool answered;
    bool simple;
    bool known;
    char answer[ANSWER_MAX];
} question_t;

typedef struct {
    src_lex_t lex;
    src_tok_t token;
} reader_t;

static const char g_word[] = "__builtin_offsetof";
static const char g_name[] = "ctest_offset_";
static question_t g_questions[QUESTIONS_MAX];
static uint32_t g_question_count;

void offset_values_reset(void)
{
    g_question_count = 0U;
}

static bool sign(const reader_t *reader, const char *word)
{
    return src_lex_tok_equals(&reader->lex, &reader->token, word);
}

static bool step(reader_t *reader)
{
    return src_lex_next(&reader->lex, &reader->token) && reader->token.kind != SRC_TOK_EOF;
}

/* `(struct row,` or `(row_t,`: the place of the name. */
static bool read_record(reader_t *reader, question_t *question)
{
    if (!step(reader) || !sign(reader, "(") || !step(reader)) {
        return false;
    }
    if ((sign(reader, "struct") || sign(reader, "union")) && !step(reader)) {
        return false;
    }
    question->record = (uint32_t)reader->token.off;
    question->record_end = (uint32_t)(reader->token.off + reader->token.len);
    return reader->token.kind == SRC_TOK_IDENT && step(reader) && sign(reader, ",");
}

/* `left.cells[2].mark)` */
static bool read_members(reader_t *reader, question_t *question)
{
    bool in_index = false;
    while (step(reader)) {
        if (sign(reader, ")")) {
            question->end = (uint32_t)(reader->token.off + reader->token.len);
            return !in_index;
        }
        bool opens = sign(reader, "[");
        bool closes = sign(reader, "]");
        bool fits = in_index ? closes || reader->token.kind == SRC_TOK_NUMBER : opens || sign(reader, ".") || reader->token.kind == SRC_TOK_IDENT;
        if (!fits) {
            return false;
        }
        in_index = opens || (in_index && !closes);
    }
    return false;
}

static bool find_questions(uint32_t unit, const char *text, size_t length, const char **error)
{
    static reader_t reader;
    memset(&reader, 0, sizeof reader);
    src_lex_init(&reader.lex, text, length, "");
    while (step(&reader)) {
        if (!sign(&reader, g_word)) {
            continue;
        }
        if (g_question_count >= (uint32_t)QUESTIONS_MAX) {
            *error = "too many uses of offsetof";
            return false;
        }
        question_t *question = &g_questions[g_question_count++];
        memset(question, 0, sizeof *question);
        question->unit = unit;
        question->offset = (uint32_t)reader.token.off;
        question->simple = read_record(&reader, question) && read_members(&reader, question);
    }
    *error = reader.lex.error;
    return reader.lex.error == NULL;
}

static bool add_text(asked_text_t *text, const char *from, size_t count)
{
    if (count > text->capacity - text->length) {
        return false;
    }
    memcpy(text->text + text->length, from, count);
    text->length += count;
    return true;
}

static bool add_question(question_t *question, uint32_t number, asked_text_t *text)
{
    static const char first[] = "enum { ";
    char begin[64];
    int count = snprintf(begin, sizeof begin, "%s%s%u = (int)", first, g_name, number);
    question->name_at = (uint32_t)(text->length + sizeof first - 1U);
    return add_text(text, begin, (size_t)count) && add_text(text, text->text + question->offset, question->end - question->offset) &&
           add_text(text, " };\n", 4U);
}

bool offset_values_ask(uint32_t unit, asked_text_t *text, const char **error)
{
    static const char file[] = "\n# 1 \"ctest_offsets\"\n";
    uint32_t first = g_question_count;
    bool begun = false;
    if (!find_questions(unit, text->text, text->length, error)) {
        return false;
    }
    for (uint32_t index = first; index < g_question_count; index++) {
        if (!g_questions[index].simple) {
            continue;
        }
        if ((!begun && !add_text(text, file, sizeof file - 1U)) || !add_question(&g_questions[index], index, text)) {
            *error = "a text is too long for the questions about offsetof";
            return false;
        }
        begun = true;
    }
    return true;
}

void offset_values_forget(uint32_t unit)
{
    for (uint32_t index = 0U; index < g_question_count; index++) {
        g_questions[index].simple = g_questions[index].simple && g_questions[index].unit != unit;
    }
}

/* The answer stands where the runner wrote the question, and each question has one. */
static question_t *question_of(uint32_t constant, uint32_t unit)
{
    unsigned number = 0U;
    const tree_node_t *item = tree_node(constant);
    if (sscanf(tree_name(item->name) + sizeof g_name - 1U, "%u", &number) != 1 || number >= g_question_count) {
        return NULL;
    }
    question_t *question = &g_questions[number];
    bool own = question->unit == unit && question->simple && question->name_at == item->offset && !question->answered;
    return own ? question : NULL;
}

static bool take_answer(uint32_t constant, uint32_t unit)
{
    question_t *question = question_of(constant, unit);
    uint32_t value = tree_node(constant)->first;
    if (question == NULL || value == TREE_NONE) {
        return false;
    }
    const char *text = tree_name(tree_node(value)->act);
    size_t length = strlen(text);
    question->answered = true;
    question->known = length > 0U && length < (size_t)NUMBER_MAX && strspn(text, "0123456789") == length;
    if (question->known) {
        (void)snprintf(question->answer, ANSWER_MAX, " == %sUL ? 1 : -1]) * %sUL)", text, text);
    }
    return true;
}

static uint32_t count_asked(uint32_t unit)
{
    uint32_t asked = 0U;
    for (uint32_t index = 0U; index < g_question_count; index++) {
        asked += g_questions[index].unit == unit && g_questions[index].simple ? 1U : 0U;
    }
    return asked;
}

bool offset_values_read(uint32_t unit, uint32_t first, const char **error)
{
    uint32_t asked = count_asked(unit);
    uint32_t taken = 0U;
    bool fits = true;
    for (uint32_t node = first; asked > 0U && node < tree_node_count(); node++) {
        const tree_node_t *item = tree_node(node);
        if (strcmp(tree_name(item->word), "EnumConstantDecl") == 0 && strncmp(tree_name(item->name), g_name, sizeof g_name - 1U) == 0) {
            fits = take_answer(node, unit) && fits;
            taken++;
        }
    }
    *error = fits && taken == asked ? *error : "the compiler did not answer exactly the questions about offsetof";
    return fits && taken == asked;
}

/* A declaration inside a function may give the name another meaning there. */
static bool means_one_type(const question_t *question)
{
    const char *text = NULL;
    size_t length = 0U;
    if (!tree_text(question->unit, &text, &length) || question->record_end > length) {
        return false;
    }
    uint32_t name = tree_name_find_part(text + question->record, question->record_end - question->record);
    for (uint32_t node = tree_unit(question->unit)->first; name != TREE_NONE && node < tree_unit_end(question->unit); node++) {
        const tree_node_t *item = tree_node(node);
        bool type = item->kind == TREE_RECORD || (item->flags & TREE_TYPEDEF) != 0U;
        if (type && item->name == name && (item->flags & TREE_FILE_SCOPE) == 0U) {
            return false;
        }
    }
    return name != TREE_NONE;
}

bool offset_values_known(uint32_t unit, uint32_t offset)
{
    for (uint32_t index = 0U; index < g_question_count; index++) {
        const question_t *question = &g_questions[index];
        if (question->unit == unit && question->offset == offset) {
            return question->known;
        }
    }
    return false;
}

/* The size of an array of the prover says that its own number is the same one: a size of -1 is an error there. */
bool offset_values_mark(const char **error)
{
    for (uint32_t index = 0U; index < g_question_count; index++) {
        question_t *question = &g_questions[index];
        question->known = question->known && means_one_type(question);
        text_change_t before = {question->unit, question->offset, "(sizeof(char[", "", 0U, 0U, 0U, false};
        text_change_t after = {question->unit, question->end, question->answer, "", 0U, 0U, 0U, false};
        if (question->known && (!text_patch_open(&before, error) || !text_patch_close(&after, error))) {
            return false;
        }
    }
    return true;
}
