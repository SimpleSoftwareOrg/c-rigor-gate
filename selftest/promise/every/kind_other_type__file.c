#include <stdint.h>
extern uint32_t f(uint32_t value);
extern const uint32_t g_value;
uint32_t caller(void) {
    return f(g_value);
}
