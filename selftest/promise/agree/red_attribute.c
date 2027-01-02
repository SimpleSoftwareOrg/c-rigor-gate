#include <stdint.h>
struct [[gnu::packed]] pair {
    uint8_t first;
    uint32_t second;
};
uint32_t module_value(uint32_t v) {
    struct pair p = {1U, 33U};
    return v + p.second;
}
