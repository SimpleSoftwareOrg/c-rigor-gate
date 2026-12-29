#include "source_words.h"
#include <string.h>
enum { SOURCE_WORD_MAX = 32 };
static bool name_in_list(const char *name, size_t length, const char *const *words, size_t count)
{
    for (size_t idx = 0U; idx < count; idx++) {
        if (length == strlen(words[idx]) && memcmp(name, words[idx], length) == 0) {
            return true;
        }
    }
    return false;
}
const char *promise_weak_kind(const char *name, size_t length)
{
    static const char *const weak_words[] = {"weak", "__weak__", "weakref", "__weakref__"};
    static const char *const alias_words[] = {"alias", "__alias__"};
    static const char *const ifunc_words[] = {"ifunc", "__ifunc__"};
    if (name_in_list(name, length, weak_words, sizeof weak_words / sizeof weak_words[0])) {
        return "weak";
    }
    if (name_in_list(name, length, alias_words, sizeof alias_words / sizeof alias_words[0])) {
        return "alias";
    }
    if (name_in_list(name, length, ifunc_words, sizeof ifunc_words / sizeof ifunc_words[0])) {
        return "ifunc";
    }
    return NULL;
}
static bool prefix_matches(const char *name, size_t length, const char *prefix)
{
    size_t size = strlen(prefix);
    return length >= size && memcmp(name, prefix, size) == 0;
}
static bool builtin_prefix(const char *name, size_t length)
{
    static const char *const prefixes[] = {"__builtin_", "__sync_", "__atomic_", "__c11_", "__CPROVER_"};
    for (size_t idx = 0U; idx < sizeof prefixes / sizeof prefixes[0]; idx++) {
        if (prefix_matches(name, length, prefixes[idx])) {
            return true;
        }
    }
    return false;
}
static bool allowed_builtin(const char *name, size_t length)
{
    static const char *const allowed[] = {
        "__builtin_offsetof", "__builtin_expect", "__builtin_add_overflow", "__builtin_sub_overflow",
        "__builtin_mul_overflow", "__builtin_trap"
    };
    return name_in_list(name, length, allowed, sizeof allowed / sizeof allowed[0]);
}
bool promise_bad_builtin(const char *name, size_t length)
{
    return builtin_prefix(name, length) && !allowed_builtin(name, length);
}
static bool reserved_start(const char *name, size_t length)
{
    return length >= 2U && name[0] == '_' && (name[1] == '_' || (name[1] >= 'A' && name[1] <= 'Z'));
}
static bool allowed_reserved(const char *name, size_t length)
{
    static const char *const allowed[] = {
        "_Alignas", "_Alignof", "_Atomic", "_Bool", "_Complex", "_Generic", "_Imaginary", "_Noreturn",
        "_Pragma", "_Static_assert", "_Thread_local", "__attribute__", "__func__", "__FILE__", "__LINE__",
        "__DATE__", "__TIME__", "__STDC__", "__STDC_VERSION__", "__STDC_HOSTED__", "__STDC_UTF_16__",
        "__STDC_UTF_32__", "__STDC_NO_ATOMICS__", "__STDC_NO_COMPLEX__", "__STDC_NO_THREADS__", "__STDC_NO_VLA__",
        "_Exit", "__assert_fail", "__extension__", "__PRETTY_FUNCTION__"
    };
    return allowed_builtin(name, length) || name_in_list(name, length, allowed, sizeof allowed / sizeof allowed[0]);
}
bool promise_bad_reserved(const char *name, size_t length)
{
    return reserved_start(name, length) && !allowed_reserved(name, length);
}
bool promise_attribute_allowed(const char *name, size_t length)
{
    static const char *const allowed[] = {
        "always_inline", "__always_inline__", "noinline", "__noinline__",
        "unused", "__unused__", "warn_unused_result", "__warn_unused_result__"
    };
    return name_in_list(name, length, allowed, sizeof allowed / sizeof allowed[0]);
}
static size_t skip_horiz(const char *text, size_t length, size_t pos)
{
    while (pos < length) {
        if (text[pos] == ' ' || text[pos] == '\t' || text[pos] == '\r' || text[pos] == '\f' || text[pos] == '\v') {
            pos++;
        } else if (text[pos] == '\\' && pos + 1U < length && text[pos + 1U] == '\n') {
            pos += 2U;
        } else {
            break;
        }
    }
    return pos;
}
static bool word_char(char chr)
{
    return (chr >= 'a' && chr <= 'z') || (chr >= 'A' && chr <= 'Z') ||
           (chr >= '0' && chr <= '9') || chr == '_';
}
static size_t skip_word(const char *text, size_t length, size_t pos, char *out)
{
    size_t written = 0U;
    while (pos < length) {
        if (text[pos] == '\\' && pos + 1U < length && text[pos + 1U] == '\n') {
            pos += 2U;
            continue;
        }
        char chr = text[pos];
        if (!word_char(chr)) {
            break;
        }
        if (written + 1U < SOURCE_WORD_MAX) {
            out[written++] = chr;
        }
        pos++;
    }
    out[written] = '\0';
    return pos;
}
static bool allowed_tail(const char *text, size_t length, size_t pos)
{
    for (size_t idx = pos; idx < length; idx++) {
        if (text[idx] == '#') {
            return false;
        }
    }
    return pos == length || text[pos] == '\n' || skip_horiz(text, length, pos) > pos;
}
static bool clang_pragma_allowed(const char *text, size_t length, size_t pos)
{
    if (pos == length || (text[pos] != ' ' && text[pos] != '\t' && text[pos] != '\\')) {
        return false;
    }
    pos = skip_horiz(text, length, pos);
    char word[SOURCE_WORD_MAX];
    pos = skip_word(text, length, pos, word);
    return strcmp(word, "diagnostic") == 0 && allowed_tail(text, length, pos);
}
bool promise_pragma_allowed(const char *text, size_t length)
{
    size_t pos = skip_horiz(text, length, 0U);
    char first[SOURCE_WORD_MAX];
    pos = skip_word(text, length, pos, first);
    if (strcmp(first, "STDC") == 0) {
        return allowed_tail(text, length, pos);
    }
    if (strcmp(first, "once") == 0) {
        return skip_horiz(text, length, pos) == length;
    }
    if (strcmp(first, "clang") != 0) {
        return false;
    }
    return clang_pragma_allowed(text, length, pos);
}
