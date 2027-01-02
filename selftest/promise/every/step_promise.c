#include "ctest/promise.h"
#include <stdint.h>
extern uint32_t step(uint32_t value);
extern uint32_t settle(uint32_t value);
#define STEP_WIDE 1
#define STEP_STOPS 2
#define STEP_SETTLES 3
#define STEP_ANY 4
#define STEP_LIMIT 5
#define STEP_HELPER 6
#define STEP_BEHIND 7
#define STEP_TABLE 8
#define STEP_ADDRESS 9
struct step_given { uint32_t value; };
struct step_got { uint32_t result; };
#if STEP_FORM == STEP_WIDE
static bool step_requires(const struct step_given *given) { return given->value < 1000U; }
#elif STEP_FORM == STEP_STOPS
static bool step_requires(const struct step_given *given) { if (given->value > 100U) { __builtin_trap(); } return true; }
#elif STEP_FORM == STEP_SETTLES
static bool step_requires(const struct step_given *given) { return settle(given->value) <= 100U; }
#elif STEP_FORM == STEP_ANY
static bool step_requires(const struct step_given *given) { (void)given; return true; }
#elif STEP_FORM == STEP_LIMIT
extern uint32_t limit;
static bool step_requires(const struct step_given *given) { return given->value <= limit; }
#elif STEP_FORM == STEP_HELPER
static uint32_t kept;
static bool is_kept(uint32_t value) { return value <= kept; }
static bool step_requires(const struct step_given *given) { return is_kept(given->value); }
#elif STEP_FORM == STEP_BEHIND
extern uint32_t limit;
static const uint32_t *const behind = &limit;
static bool step_requires(const struct step_given *given) { return given->value <= *behind; }
#elif STEP_FORM == STEP_ADDRESS
static uint32_t held;
static bool step_requires(const struct step_given *given) { return &held != NULL && given->value <= 100U; }
#elif STEP_FORM == STEP_TABLE
static const uint32_t limits[2] = { 100U, 1U };
static bool step_requires(const struct step_given *given) { return given->value <= limits[0]; }
#else
static bool step_requires(const struct step_given *given) { return given->value <= 100U; }
#endif
static bool step_ensures(const struct step_given *given, const struct step_got *got) { return given->value > 100U || got->result <= 100U; }
#ifndef STEP_RUN
#define STEP_RUN { got->result = step(given->value); }
#endif
static void step_run(const struct step_given *given, struct step_got *got) STEP_RUN
static void step_draw(ctest_draw_t *draw, struct step_given *given) { (void)draw; given->value = 0U; }
PROMISE(step)
CTEST_SUITE("callers_step", { "step", t_step })
