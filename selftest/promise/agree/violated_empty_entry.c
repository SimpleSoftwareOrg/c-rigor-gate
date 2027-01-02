#include <stdint.h>
typedef uint32_t (*step_t)(uint32_t value);
static uint32_t add(uint32_t value) {
    return value + 33U;
}
static const step_t g_steps[4] = {add, 0, add, add};
uint32_t module_value(uint32_t v) {
    return g_steps[v % 4U](v);
}
