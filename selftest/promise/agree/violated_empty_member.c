#include <stdint.h>
struct step {
    uint32_t more;
    void (*go)(uint32_t *value);
};
static void add(uint32_t *value) {
    *value += 33U;
}
static const struct step g_steps[2] = {{1U, add}, {2U, 0}};
uint32_t module_value(uint32_t v) {
    g_steps[v > 99U ? 1U : 0U].go(&v);
    return v;
}
