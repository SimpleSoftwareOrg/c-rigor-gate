#include <stdint.h>
struct flags {
    uint8_t low;
    uint32_t high;
};
uint32_t module_value(uint32_t v) {
    struct flags f = {(uint8_t)(v & 127U), 33U};
    uint32_t picked = v > 5U ? f.high : 33U;
    return f.low + picked;
}
