#include <stdint.h>
#include "rt/require.h"
extern uint32_t f(uint32_t value);
[[nodiscard]] uint32_t c23_front_bad(void) { return f(200U); }
[[nodiscard]] uint32_t c23_front_good(uint32_t value) { rigor_require(value <= 100U); return f(value); }
uint32_t [[clang::annotate_type("mark")]] c23_mid_bad(void) { return f(200U); }
uint32_t [[clang::annotate_type("mark")]] c23_mid_good(uint32_t value) { rigor_require(value <= 100U); return f(value); }
uint32_t c23_after_bad(void) [[clang::annotate_type("mark")]] { return f(200U); }
uint32_t c23_after_good(uint32_t value) [[clang::annotate_type("mark")]] { rigor_require(value <= 100U); return f(value); }
