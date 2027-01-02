#include <stdint.h>
typedef uint32_t (*step_t)(void);
static uint32_t step(void) {
    return __func__ == "step" ? 33U : 34U;
}
static const step_t g_steps[1] = {step};
uint32_t module_value(uint32_t v) {
    return v + g_steps[0]();
}
