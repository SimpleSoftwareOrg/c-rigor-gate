#include "text.h"

#include <stdio.h>

static int failed = 0;

static void check(const char *name, bool is_right)
{
    failed += !is_right;
    printf("%s - %s\n", is_right ? "ok" : "not ok", name);
}

static bool is_same_in_a_table(struct text value, const char *wanted)
{
    static const char *const names[] = {"", "a", "ab", "abc", "abd", "b", "loc", "range"};
    size_t found = 0;
    size_t expected = 0;
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) {
        found += text_is(value, names[i]) ? i + 1 : 0;
        expected += wanted != NULL && strcmp(names[i], wanted) == 0 ? i + 1 : 0;
    }
    return found == expected;
}

int main(void)
{
    static const char bytes[] = "abc\0d";
    const struct text nothing = {NULL, 0};
    puts("1..7");
    check("a text is the name with the same bytes", text_is((struct text){bytes, 3}, "abc"));
    check("a text is no name that is longer or shorter", !text_is((struct text){bytes, 2}, "abc") && !text_is((struct text){bytes, 3}, "ab"));
    check("a text is no name that differs after the first byte", !text_is((struct text){bytes, 3}, "abd"));
    check("a text with a zero byte is not the name before it", !text_is((struct text){bytes, 4}, "abc") && !text_is((struct text){bytes + 3, 1}, ""));
    check("a text without bytes is the empty name and no other", text_is(nothing, "") && !text_is(nothing, "a"));
    check("a name from a table gives the same answers", is_same_in_a_table((struct text){bytes, 2}, "ab") && is_same_in_a_table(nothing, "") &&
                                                            is_same_in_a_table((struct text){bytes, 4}, NULL));
    check("a text of a name has its length", text_of("abc").length == 3 && text_of(bytes).length == 3 && text_of("").length == 0);
    return failed == 0 ? 0 : 1;
}
