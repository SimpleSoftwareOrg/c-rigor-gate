#include "ctest/promise.h"
#include <stdint.h>
extern uint32_t own_caller(uint32_t value);
struct own_caller_given { uint32_t value; };
struct own_caller_got { uint32_t result; };
static bool own_caller_requires(const struct own_caller_given *given) { return given->value <= 100U; }
static bool own_caller_ensures(const struct own_caller_given *given, const struct own_caller_got *got) { return got->result == given->value; }
static void own_caller_run(const struct own_caller_given *given, struct own_caller_got *got) { got->result = own_caller(given->value); }
static void own_caller_draw(ctest_draw_t *draw, struct own_caller_given *given) { (void)draw; given->value = 0U; }
PROMISE(own_caller)
CTEST_SUITE("promise_every_own_caller", { "own_caller", t_own_caller })
