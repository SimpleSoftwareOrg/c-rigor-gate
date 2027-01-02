#include <stdint.h>
extern void helper(uint32_t *out);
extern uint32_t f(uint32_t value);
void caller(void) {
    uint32_t value = 0U;
    helper(&value);
    (void)f(value);
}
