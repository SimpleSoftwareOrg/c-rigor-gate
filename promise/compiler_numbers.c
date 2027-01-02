#include "compiler_numbers.h"

#include "guard.h"
#include "tree.h"
#include "tree_json.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { QUESTIONS_MAX = 1U << 16, WORDS_MAX = 1U << 22, FRAME_MAX = 256 };

typedef struct {
    uint32_t place;
    uint32_t from;
    uint32_t length;
    size_t name_at;
    bool known;
    long value;
} question_t;

static question_t g_questions[QUESTIONS_MAX];
static uint32_t g_count;
static uint32_t g_read;
static char g_words[WORDS_MAX];
static size_t g_word_bytes;
static uint32_t g_order[QUESTIONS_MAX];
static char g_text[PROMISE_INPUT_LIMIT_BYTES];

void compiler_numbers_reset(void)
{
    g_count = 0U;
    g_read = 0U;
    g_word_bytes = 0U;
}

bool compiler_numbers_ask(const compiler_question_t *wanted, uint32_t *number, const char **error)
{
    if (g_count >= (uint32_t)QUESTIONS_MAX || wanted->length > sizeof g_words - g_word_bytes) {
        *error = "too many numbers to ask the compiler for";
        return false;
    }
    memcpy(g_words + g_word_bytes, wanted->expression, wanted->length);
    question_t question = {wanted->place, (uint32_t)g_word_bytes, (uint32_t)wanted->length, 0U, false, 0};
    *number = g_count;
    g_questions[g_count++] = question;
    g_word_bytes += wanted->length;
    return true;
}

static int by_place(const void *left, const void *right)
{
    uint32_t one = *(const uint32_t *)left;
    uint32_t two = *(const uint32_t *)right;
    if (g_questions[one].place != g_questions[two].place) {
        return g_questions[one].place < g_questions[two].place ? -1 : 1;
    }
    return one < two ? -1 : one > two ? 1 : 0;
}

static bool add(size_t *length, const char *from, size_t count)
{
    if (count > sizeof g_text - *length) {
        return false;
    }
    memcpy(g_text + *length, from, count);
    *length += count;
    return true;
}

static bool add_question(size_t *length, uint32_t number)
{
    static const char first[] = "\nenum { ";
    question_t *question = &g_questions[number];
    char begin[64];
    int count = snprintf(begin, sizeof begin, "%sctest_value_%u = (long)(", first, number);
    question->name_at = *length + sizeof first - 1U;
    return add(length, begin, (size_t)count) && add(length, g_words + question->from, question->length) && add(length, ") };\n", 5U);
}

static bool write_questions(uint32_t unit, size_t *length)
{
    const char *text = NULL;
    size_t size = 0U;
    size_t pos = 0U;
    uint32_t asked = g_count - g_read;
    if (!tree_text(unit, &text, &size)) {
        return false;
    }
    for (uint32_t index = 0U; index < asked; index++) {
        g_order[index] = g_read + index;
    }
    qsort(g_order, asked, sizeof g_order[0], by_place);
    for (uint32_t index = 0U; index < asked; index++) {
        size_t place = g_questions[g_order[index]].place;
        if (place < pos || place > size || !add(length, text + pos, place - pos) || !add_question(length, g_order[index])) {
            return false;
        }
        pos = place;
    }
    return add(length, text + pos, size - pos);
}

/* What stands behind a word in an answer, or NULL. A line break never stands inside of a text there, so `\n  "name"` is the one of the constant. */
static const char *behind(const char *from, const char *end, const char *word)
{
    size_t size = strlen(word);
    const char *at = from;
    while (at != NULL && (size_t)(end - at) >= size && memcmp(at, word, size) != 0) {
        at = memchr(at + 1, word[0], (size_t)(end - at) - 1U);
    }
    return at != NULL && (size_t)(end - at) >= size ? at + size : NULL;
}

static bool read_value(const char *from, const char *end, long *value)
{
    const char *found = behind(from, end, "\"value\": \"");
    char *last = NULL;
    if (found == NULL) {
        return false;
    }
    errno = 0;
    *value = strtol(found, &last, 10);
    return errno == 0 && last != found && *last == '"';
}

static bool number_is(const char *text, char close, size_t wanted)
{
    char *last = NULL;
    errno = 0;
    unsigned long number = text == NULL ? 0UL : strtoul(text, &last, 10);
    return last != NULL && last != text && *last == close && errno == 0 && number == wanted;
}

/* The answer stands where the runner wrote the question, and it has its name. */
static bool answers(uint32_t number, const char *from, const char *end)
{
    const char *place = behind(from, end, "\n    \"offset\": ");
    const char *name = behind(from, end, "\n  \"name\": \"ctest_value_");
    return behind(from, end, "\n  \"kind\": \"EnumConstantDecl\"") != NULL &&
           number_is(place, ',', g_questions[number].name_at) && number_is(name, '"', number);
}

/* One answer is one object of JSON. A conversion to or from a floating number has that word in its name, and so has the number itself. */
static bool take_answer(uint32_t number, const char **at, const char *end)
{
    question_t *question = &g_questions[number];
    const char *close = behind(*at, end, "\n}\n");
    if (close == NULL || !answers(number, *at, close) || !read_value(*at, close, &question->value)) {
        return false;
    }
    question->known = behind(*at, close, "Floating") == NULL;
    *at = close;
    return true;
}

/* As many answers as questions, in the same order, and nothing behind them. */
static bool read_answers(size_t length)
{
    const char *at = promise_stdout_buf();
    const char *end = at + length;
    for (uint32_t index = 0U; index < g_count - g_read; index++) {
        if (!take_answer(g_order[index], &at, end)) {
            return false;
        }
    }
    return at == end;
}

bool compiler_numbers_read(const promise_opts_t *opts, uint32_t unit, const char **error)
{
    size_t length = 0U;
    if (g_read == g_count) {
        return true;
    }
    if (!write_questions(unit, &length)) {
        *error = "a text is too long for the questions to the compiler";
        return false;
    }
    tree_question_t question = {g_text, length, false, 0U};
    if (!tree_read_again(opts, &question, error)) {
        return false;
    }
    *error = NULL;
    if (question.read && !read_answers(question.answered)) {
        *error = "the compiler did not answer exactly the questions about the numbers";
        return false;
    }
    g_read = g_count;
    return true;
}

bool compiler_number(uint32_t number, long *value)
{
    *value = g_questions[number].value;
    return number < g_read && g_questions[number].known;
}

static bool keep(const char *text, const char **kept)
{
    uint32_t name = tree_add_name(text, strlen(text));
    *kept = tree_name(name);
    return name != TREE_NONE;
}

/* A size of -1 is an error for the prover. Two numbers of 32 bits are compared as such: `case -1:` of an unsigned value is 4294967295. */
bool compiler_number_frame(const char *cast, const char *value, const char **before, const char **after)
{
    char text[FRAME_MAX];
    const char *wide = strcmp(cast, "unsigned int") == 0 ? "unsigned int" : "unsigned long";
    (void)snprintf(text, sizeof text, "((%s)((int)sizeof(char[((%s)(", cast, wide);
    if (!keep(text, before)) {
        return false;
    }
    int count = snprintf(text, sizeof text, ")) == (%s)(%s%s) ? 1 : -1]) * (%s%s)))", wide, value, value[0] == '-' ? "L" : "UL", value,
                         value[0] == '-' ? "L" : "UL");
    return count > 0 && (size_t)count < sizeof text && keep(text, after);
}
