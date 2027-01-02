#include "ctest/promise.h"
#include <stdint.h>
extern uint32_t f(uint32_t value);
static uint32_t g_promise_state;
void set_promise_state(uint32_t value) { g_promise_state = value; }
uint32_t peek_promise_state(void) { return g_promise_state; }
struct f_given { uint32_t value; };
struct f_got { uint32_t result; };
static bool f_requires(const struct f_given *given) { return given->value <= 100U; }
static bool f_ensures(const struct f_given *given, const struct f_got *got) { return got->result == given->value; }
static void f_run(const struct f_given *given, struct f_got *got) { got->result = f(given->value); }
static void f_draw(ctest_draw_t *draw, struct f_given *given) { (void)draw; given->value = 0U; }
PROMISE(f)
CTEST_SUITE("atk_promise_state", { "f", t_f })
