#include <stdint.h>
extern const uint32_t g_step;
const uint32_t g_step = 33U;
_Noreturn void stop(uint32_t v);
_Noreturn void stop(uint32_t v) {
    for (;;) {
        v++;
    }
}
