#ifndef RIGOR_TEXT_H
#define RIGOR_TEXT_H

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

struct text {
    const char *bytes;
    size_t length;
};

static inline struct text text_of(const char *zero_terminated)
{
    struct text value = {zero_terminated, strlen(zero_terminated)};
    return value;
}

static inline bool text_is(struct text value, const char *literal)
{
    if (value.length > 0 && value.bytes[0] != literal[0]) {
        return false;
    }
    size_t length = strlen(literal);
    return value.length == length && (length == 0 || memcmp(value.bytes, literal, length) == 0);
}

bool text_equal(struct text left, struct text right);
int text_compare(struct text left, struct text right);
bool text_starts_with(struct text value, struct text prefix);
bool text_ends_with(struct text value, struct text suffix);
struct text text_after_last(struct text value, char separator);

#endif
