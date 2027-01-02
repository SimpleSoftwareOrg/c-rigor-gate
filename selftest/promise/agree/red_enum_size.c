#include <stdint.h>
enum tone { TONE_LOW, TONE_HIGH };
typedef enum tone tone_t;
static const uint8_t g_steps[((tone_t)-1 < 0) ? 33 : 34] = {0U};
uint32_t module_value(uint32_t v) {
    return v + (uint32_t)sizeof(g_steps) + g_steps[0];
}
