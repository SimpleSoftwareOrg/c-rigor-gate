#include <stdint.h>
extern uint32_t f(uint32_t value);
static inline uint32_t shared_same(uint32_t value) { return f(value); }
