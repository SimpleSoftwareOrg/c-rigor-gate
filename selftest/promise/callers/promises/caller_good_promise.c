#include "ctest/promise.h"
#include <stdint.h>
extern uint32_t caller(uint32_t value);
struct caller_given { uint32_t value; };
struct caller_got { uint32_t result; };
static bool caller_requires(const struct caller_given *given) { return given->value <= 100U; }
static bool caller_ensures(const struct caller_given *given, const struct caller_got *got) { return got->result == given->value; }
static void caller_run(const struct caller_given *given, struct caller_got *got) { got->result = caller(given->value); }
static void caller_draw(ctest_draw_t *draw, struct caller_given *given) { (void)draw; given->value = 0U; }
PROMISE(caller)
CTEST_SUITE("callers_good_caller_promise", { "caller", t_caller })
