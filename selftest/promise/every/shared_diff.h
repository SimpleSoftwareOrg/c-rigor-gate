#include <stdint.h>
extern uint32_t f(uint32_t value);
#ifndef SHARED_LIMIT
#define SHARED_LIMIT 1U
#endif
static inline uint32_t shared_diff(void) { return f(SHARED_LIMIT); }
