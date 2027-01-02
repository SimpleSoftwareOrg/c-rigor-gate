#include "two_texts.h"

#include "limits.h"
#include "refusal.h"
#include "system_text.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static const char g_begin[] = "#pragma";
static const char *const g_words[] = {" gate two_texts ", " gate two_readings "};

enum { DIGEST_LENGTH = 64 };

static bool digest_sign(char sign)
{
    return (sign >= '0' && sign <= '9') || (sign >= 'a' && sign <= 'f');
}

static bool is_digest(const char *digest)
{
    for (size_t pos = 0U; pos < (size_t)DIGEST_LENGTH; pos++) {
        if (!digest_sign(digest[pos])) {
            return false;
        }
    }
    return true;
}

static bool same_words(const char *words, size_t length, const char *wanted)
{
    size_t begins = strlen(wanted);
    return length == begins + (size_t)DIGEST_LENGTH && memcmp(words, wanted, begins) == 0 && is_digest(words + begins);
}

bool two_texts_words(const char *words, size_t length)
{
    for (size_t index = 0U; index < sizeof g_words / sizeof g_words[0]; index++) {
        if (same_words(words, length, g_words[index])) {
            return true;
        }
    }
    return false;
}

size_t two_texts_line(const char *text, size_t length)
{
    size_t begins = sizeof g_begin - 1U;
    size_t end = system_text_line_end(text, length, 0U);
    bool found = end < length && end > begins && memcmp(text, g_begin, begins) == 0 && two_texts_words(text + begins, end - begins);
    return found ? end : 0U;
}

static uint32_t marker_line(const char *text, size_t length, size_t pos)
{
    uint32_t line = 0U;
    for (pos += 2U; pos < length && text[pos] >= '0' && text[pos] <= '9' && line < UINT32_MAX / 10U - 1U; pos++) {
        line = line * 10U + (uint32_t)(text[pos] - '0');
    }
    return line;
}

static promise_refusal_kind_t kind_at(const char *text, size_t length, size_t offset)
{
    size_t words = offset + sizeof g_begin - 1U;
    size_t end = system_text_line_end(text, length, offset);
    return end > words && same_words(text + words, end - words, g_words[0]) ? REFUSE_TWO_TEXTS : REFUSE_TWO_READINGS;
}

void two_texts_refuse(const char *text, size_t length, size_t offset, const char *shown_path)
{
    promise_refusal_place_t place = {0U, offset};
    static system_marker_t marker;
    promise_refusal_kind_t kind = kind_at(text, length, offset);
    size_t next = system_text_line_end(text, length, offset) + 1U;
    if (!system_text_marker_at(text, length, next)) {
        promise_refuse(kind, &place, shown_path, 0U, NULL);
        return;
    }
    system_text_marker(text, system_text_line_end(text, length, next), next, &marker);
    uint32_t line = marker_line(text, length, next);
    if (promise_refusal_visited()) {
        (void)fprintf(stderr, "promise: %s:%u: here %s\n", marker.path, line,
                      kind == REFUSE_TWO_TEXTS ? "a program and a shared object get two texts" : "the text asks for the place where it is read");
    }
    promise_refuse(kind, &place, marker.path, line, NULL);
}
