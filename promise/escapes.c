#include "escapes.h"

#include <string.h>

enum { OCTAL_MAX = 3 };

static bool digit(char sign)
{
    return sign >= '0' && sign <= '9';
}

static bool octal(char sign)
{
    return sign >= '0' && sign <= '7';
}

static bool hexadecimal(char sign)
{
    return digit(sign) || (sign >= 'a' && sign <= 'f') || (sign >= 'A' && sign <= 'F');
}

/* The literal ends with a quote, so there is always a next sign. */
static bool read_octal(const char *text, size_t *pos)
{
    size_t count = 0U;
    while (count < (size_t)OCTAL_MAX && octal(text[*pos])) {
        (*pos)++;
        count++;
    }
    return !digit(text[*pos]);
}

static bool read_hexadecimal(const char *text, size_t *pos)
{
    size_t begin = *pos;
    while (hexadecimal(text[*pos])) {
        (*pos)++;
    }
    return *pos > begin;
}

/* `pos` stands after the backslash. */
static bool read_escape(const char *text, size_t *pos, bool prefix)
{
    char sign = text[*pos];
    if (octal(sign)) {
        return read_octal(text, pos);
    }
    (*pos)++;
    if (sign == 'x') {
        return read_hexadecimal(text, pos);
    }
    if (sign == 'u' || sign == 'U') {
        return !prefix && read_hexadecimal(text, pos);
    }
    return sign != '\0' && strchr("abfnrtv\\'\"?", sign) != NULL;
}

bool escapes_plain(const char *text, size_t length)
{
    bool prefix = text[0] != '"' && text[0] != '\'';
    size_t pos = prefix ? 1U : 0U;
    bool character = text[pos] == '\'';
    for (pos++; pos + 1U < length;) {
        if (text[pos] == '\\') {
            pos++;
            if (!read_escape(text, &pos, prefix)) {
                return false;
            }
        } else if ((prefix || character) && (unsigned char)text[pos] >= 0x80U) {
            return false;
        } else {
            pos++;
        }
    }
    return true;
}
