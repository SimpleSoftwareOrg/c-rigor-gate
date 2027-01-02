#include "action_words.h"

#include "buffer.h"

static const char opening[] = "] Stderr:";

enum { MOST_BYTES = 1500 };

static struct text take_line(struct text *rest)
{
    const char *end = rest->length == 0 ? NULL : memchr(rest->bytes, '\n', rest->length);
    size_t length = end == NULL ? rest->length : (size_t)(end - rest->bytes);
    struct text line = {rest->bytes, length};
    size_t taken = end == NULL ? length : length + 1;
    *rest = (struct text){rest->bytes + taken, rest->length - taken};
    return line;
}

static bool opens_words(struct text line)
{
    return text_starts_with(line, text_of("[")) && text_ends_with(line, text_of(opening));
}

struct text action_words(struct arena *arena, struct text errors)
{
    struct buffer words;
    bool inside = false;
    buffer_start(&words, arena);
    while (errors.length > 0) {
        struct text line = take_line(&errors);
        if (inside && (text_starts_with(line, text_of("[")) || buffer_text(&words).length >= MOST_BYTES)) {
            break;
        }
        if (inside && line.length > 0) {
            buffer_add_text(&words, line);
            buffer_add_byte(&words, '\n');
        }
        inside = inside || opens_words(line);
    }
    return buffer_text(&words);
}
