#include "ctest/promise.h"
#include <stdint.h>
extern uint32_t h(uint32_t *value);
struct h_given { uint32_t value; };
struct h_got { uint32_t result; };
static bool h_requires(const struct h_given *given) { return given->value <= 100U; }
static bool h_ensures(const struct h_given *given, const struct h_got *got) { return got->result == given->value; }
static void h_run(const struct h_given *given, struct h_got *got) { uint32_t cell = given->value; got->result = h(&cell); }
static void h_draw(ctest_draw_t *draw, struct h_given *given) { (void)draw; given->value = 0U; }
PROMISE(h)
CTEST_SUITE("callers_h_promise", { "h", t_h })
