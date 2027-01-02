#include <stdint.h>
#include "rt/require.h"
extern uint32_t f(uint32_t value);
_Noreturn void noreturn_bad(void) { (void)f(200U); }
_Noreturn void noreturn_good(uint32_t value) { rigor_require(value <= 100U); (void)f(value); }
static inline uint32_t static_inline_bad(void) { return f(200U); }
static inline uint32_t static_inline_good(uint32_t value) { rigor_require(value <= 100U); return f(value); }
extern inline uint32_t extern_inline_bad(void) { return f(200U); }
extern inline uint32_t extern_inline_good(uint32_t value) { rigor_require(value <= 100U); return f(value); }
__extension__ uint32_t extension_bad(void) { return f(200U); }
__extension__ uint32_t extension_good(uint32_t value) { rigor_require(value <= 100U); return f(value); }
