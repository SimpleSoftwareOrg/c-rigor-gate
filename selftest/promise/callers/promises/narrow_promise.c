#include "ctest/promise.h"
#include <stdint.h>
extern uint32_t narrow(uint32_t value);
struct narrow_given { uint8_t value; };
struct narrow_got { uint32_t result; };
static bool narrow_requires(const struct narrow_given *given) { return given->value <= 100U; }
static bool narrow_ensures(const struct narrow_given *given, const struct narrow_got *got) { return got->result == given->value; }
static void narrow_run(const struct narrow_given *given, struct narrow_got *got) { got->result = narrow(given->value); }
static void narrow_draw(ctest_draw_t *draw, struct narrow_given *given) { (void)draw; given->value = 0U; }
PROMISE(narrow)
CTEST_SUITE("callers_narrow_promise", { "narrow", t_narrow })
