#include "ctest/promise.h"

#include <stdint.h>

struct keep_fn_given { uint32_t x; };
struct keep_fn_got { uint32_t y; };
static bool keep_fn_requires(const struct keep_fn_given *given) { return given->x < 10U; }
static bool keep_fn_ensures(const struct keep_fn_given *given, const struct keep_fn_got *got) { return got->y == given->x; }
static void keep_fn_run(const struct keep_fn_given *given, struct keep_fn_got *got) { (void)given; (void)got; }
static void keep_fn_draw(ctest_draw_t *draw, struct keep_fn_given *given) { (void)draw; (void)given; }
PROMISE(keep_fn)

struct added_fn_given { uint32_t x; };
struct added_fn_got { uint32_t y; };
static bool added_fn_requires(const struct added_fn_given *given) { return given->x < 8U; }
static bool added_fn_ensures(const struct added_fn_given *given, const struct added_fn_got *got) { return got->y == given->x; }
static void added_fn_run(const struct added_fn_given *given, struct added_fn_got *got) { (void)given; (void)got; }
static void added_fn_draw(ctest_draw_t *draw, struct added_fn_given *given) { (void)draw; (void)given; }
PROMISE(added_fn)

CTEST_SUITE("multi_new", { "keep_fn", t_keep_fn }, { "added_fn", t_added_fn })
