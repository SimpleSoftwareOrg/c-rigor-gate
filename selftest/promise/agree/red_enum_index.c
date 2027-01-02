#include <stdint.h>
enum tone { TONE_LOW, TONE_HIGH };
uint32_t module_value(uint32_t v) {
    uint32_t steps[3] = {33U, 44U, 55U};
    const uint32_t *middle = &steps[1];
    enum tone t = (enum tone)(v > 100U ? 0 : -1);
    return v + middle[t];
}
