#include <stdint.h>
extern uint32_t f(uint32_t value);
extern uint32_t missing_u32(void);
extern _Bool missing_ok(uint32_t value);
extern void missing_touch(void);
extern _Noreturn void missing_end(void);
extern const uint32_t missing_limit;
static uint32_t held = 1U;
uint32_t *held_place(void) { return &held; }
static void end_between(void) { missing_end(); }
static void touch_between(void) { missing_touch(); }
uint32_t missing_value(void) { return f(missing_u32()); }
uint32_t missing_effect(void) { held = 1U; touch_between(); return f(held); }
uint32_t missing_after(void) { uint32_t got = f(1U); missing_touch(); return got; }
uint32_t guard_missing(uint32_t value) { return missing_ok(value) ? f(value) : 0U; }
uint32_t guard_ends(uint32_t value) { if (value > 100U) { end_between(); } return f(value); }
uint32_t object_value(void) { return f(missing_limit); }
uint32_t object_guard(void) { return missing_limit == 0U ? f(1U) : f(200U); }
uint32_t whole(void) { held = 1U; return f(held); }
