#include <stdint.h>
struct pair {
    uint32_t first;
    uint32_t second;
};
uint32_t module_value(uint32_t v) {
    struct pair p = {v, 33U};
    p = (struct pair){p.second, p.first};
    return p.second == 33U ? v + 33U : 0U;
}
