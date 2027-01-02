#include <stdint.h>
struct flags {
    uint32_t low : 7;
    uint32_t high : 25;
};
uint32_t module_value(uint32_t v) {
    struct flags f = {v, 33U};
    return f.low + f.high;
}
