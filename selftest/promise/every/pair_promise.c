#include "ctest/promise.h"
#include <stdint.h>
extern uint32_t pair(uint32_t left, uint32_t right);
struct pair_given { uint32_t left; uint32_t right; };
struct pair_got { uint32_t result; };
static bool pair_requires(const struct pair_given *given) { return given->left <= given->right && given->right <= 100U; }
static bool pair_ensures(const struct pair_given *given, const struct pair_got *got) { return given->right > 100U || got->result <= 100U; }
#ifndef PAIR_RUN
#define PAIR_RUN { got->result = pair(given->left, given->right); }
#endif
static void pair_run(const struct pair_given *given, struct pair_got *got) PAIR_RUN
static void pair_draw(ctest_draw_t *draw, struct pair_given *given) { (void)draw; given->left = 0U; given->right = 0U; }
PROMISE(pair)
CTEST_SUITE("callers_pair", { "pair", t_pair })
