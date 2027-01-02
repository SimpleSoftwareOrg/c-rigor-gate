#include "ctest/promise.h"
#include <stdint.h>
#include <string.h>
extern uint32_t f(uint32_t value);
struct span { const char *begin; const char *end; };
struct f_given { uint32_t value; };
struct f_got { uint32_t result; };
static bool f_requires(const struct f_given *given) {
    static const char text[] = "abcdefgh";
    struct span span = {text, text + 5};
    struct span other = span;
    return given->value <= (uint32_t)(other.end - other.begin) * 20U && memcmp(text, text, 1U) == 0;
}
static bool f_ensures(const struct f_given *given, const struct f_got *got) { return got->result == given->value; }
static void f_run(const struct f_given *given, struct f_got *got) { got->result = f(given->value); }
static void f_draw(ctest_draw_t *draw, struct f_given *given) { (void)draw; given->value = 0U; }
PROMISE(f)
CTEST_SUITE("callers_f", { "f", t_f })
