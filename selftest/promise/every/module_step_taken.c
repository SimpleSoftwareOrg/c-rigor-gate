#include <stdint.h>
uint32_t f(uint32_t value);
uint32_t step(uint32_t value);
typedef uint32_t (*step_fn_t)(uint32_t value);
step_fn_t taken(void);
uint32_t step(uint32_t value) { return f(value); }
step_fn_t taken(void) { return step; }
