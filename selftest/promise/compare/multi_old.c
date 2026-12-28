#include "ctest/promise.h"

#include <stdint.h>

struct keep_fn_given { uint32_t x; };
struct keep_fn_got { uint32_t y; };
static bool keep_fn_requires(const struct keep_fn_given *given) { return given->x < 10U; }
static bool keep_fn_ensures(const struct keep_fn_given *given, const struct keep_fn_got *got) { return got->y == given->x; }
static void keep_fn_run(const struct keep_fn_given *given, struct keep_fn_got *got) { (void)given; (void)got; }
static void keep_fn_draw(ctest_draw_t *draw, struct keep_fn_given *given) { (void)draw; (void)given; }
PROMISE(keep_fn)

struct gone_fn_given { uint32_t x; };
struct gone_fn_got { uint32_t y; };
static bool gone_fn_requires(const struct gone_fn_given *given) { return given->x < 5U; }
static bool gone_fn_ensures(const struct gone_fn_given *given, const struct gone_fn_got *got) { return got->y == given->x; }
static void gone_fn_run(const struct gone_fn_given *given, struct gone_fn_got *got) { (void)given; (void)got; }
static void gone_fn_draw(ctest_draw_t *draw, struct gone_fn_given *given) { (void)draw; (void)given; }
PROMISE(gone_fn)

CTEST_SUITE("multi_old", { "keep_fn", t_keep_fn }, { "gone_fn", t_gone_fn })
