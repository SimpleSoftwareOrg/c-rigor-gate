#include "ctest/promise.h"
#include <stdint.h>
extern uint32_t real(double value);
#ifndef REAL_MEMBER
#define REAL_MEMBER double
#endif
struct real_given { REAL_MEMBER value; };
struct real_got { uint32_t result; };
static bool real_requires(const struct real_given *given) { return given->value == 0; }
static bool real_ensures(const struct real_given *given, const struct real_got *got) { (void)given; return got->result <= 1U; }
#ifndef REAL_RUN
#define REAL_RUN { got->result = real(given->value); }
#endif
static void real_run(const struct real_given *given, struct real_got *got) REAL_RUN
static void real_draw(ctest_draw_t *draw, struct real_given *given) { (void)draw; given->value = 0; }
PROMISE(real)
CTEST_SUITE("callers_real", { "real", t_real })
