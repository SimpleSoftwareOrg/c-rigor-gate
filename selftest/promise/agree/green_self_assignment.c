#include <stdint.h>
struct pair {
    uint32_t first;
    uint32_t second;
};
static struct pair turned(struct pair p) {
    p = (struct pair){p.second, p.first};
    return p;
}
uint32_t module_value(uint32_t v) {
    struct pair p = {v, 33U};
    p = turned(p);
    return p.first == 33U && p.second == v ? v + 33U : 0U;
}
