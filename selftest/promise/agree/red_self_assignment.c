#include <stdint.h>
struct pair {
    uint32_t first;
    uint32_t second;
};
uint32_t module_value(uint32_t v) {
    struct pair p = {.second = 33U, .first = p.second};
    return v + p.second;
}
