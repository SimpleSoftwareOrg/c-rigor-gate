#include <stdint.h>
extern uint32_t f(uint32_t value);
static inline uint32_t held(void) { volatile uint32_t v = 5U; return v; }
static inline uint32_t plain(void) { return 5U; }
