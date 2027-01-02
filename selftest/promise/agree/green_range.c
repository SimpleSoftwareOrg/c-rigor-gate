#include <stdint.h>
extern int print_all(const char *format, ...);
static const uint8_t g_steps[5] = {[1] = 33U, [3] = 33U};
uint32_t module_value(uint32_t v) {
    return v + g_steps[v > 5U ? 1 : 3];
}
