#include "two_texts.h"

#include "limits.h"
#include "refusal.h"
#include "system_text.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static const char g_begin[] = "#pragma";
static const char g_words[] = " gate two_texts ";

enum { DIGEST_LENGTH = 64 };

static bool digest_sign(char sign)
{
    return (sign >= '0' && sign <= '9') || (sign >= 'a' && sign <= 'f');
}

bool two_texts_words(const char *words, size_t length)
{
    size_t begins = sizeof g_words - 1U;
    if (length != begins + (size_t)DIGEST_LENGTH || memcmp(words, g_words, begins) != 0) {
        return false;
    }
    for (size_t pos = begins; pos < length; pos++) {
        if (!digest_sign(words[pos])) {
            return false;
        }
    }
    return true;
}

size_t two_texts_line(const char *text, size_t length)
{
    size_t begins = sizeof g_begin - 1U;
    size_t whole = begins + sizeof g_words - 1U + (size_t)DIGEST_LENGTH;
    bool found = length > whole && text[whole] == '\n' && memcmp(text, g_begin, begins) == 0 && two_texts_words(text + begins, whole - begins);
    return found ? whole : 0U;
}

static uint32_t marker_line(const char *text, size_t length, size_t pos)
{
    uint32_t line = 0U;
    for (pos += 2U; pos < length && text[pos] >= '0' && text[pos] <= '9' && line < UINT32_MAX / 10U - 1U; pos++) {
        line = line * 10U + (uint32_t)(text[pos] - '0');
    }
    return line;
}

void two_texts_refuse(const char *text, size_t length, size_t offset, const char *shown_path)
{
    promise_refusal_place_t place = {0U, offset};
    static system_marker_t marker;
    size_t next = system_text_line_end(text, length, offset) + 1U;
    if (!system_text_marker_at(text, length, next)) {
        promise_refuse(REFUSE_TWO_TEXTS, &place, shown_path, 0U, NULL);
        return;
    }
    system_text_marker(text, system_text_line_end(text, length, next), next, &marker);
    uint32_t line = marker_line(text, length, next);
    if (promise_refusal_visited()) {
        (void)fprintf(stderr, "promise: %s:%u: here a program and a shared object get two texts\n", marker.path, line);
    }
    promise_refuse(REFUSE_TWO_TEXTS, &place, marker.path, line, NULL);
}
