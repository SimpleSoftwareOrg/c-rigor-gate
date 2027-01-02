#include <stdint.h>
typedef uint32_t (*step_t)(uint32_t value);
static uint32_t add(uint32_t value) {
    return value + 33U;
}
static const step_t g_steps[4] = {add, 0, add, add};
static const step_t g_full[2] = {add, add};
uint32_t module_value(uint32_t v) {
    uint32_t place = v % 4U;
    return g_steps[place] == 0 ? g_full[v % 2U](v) : g_steps[place](v);
}
