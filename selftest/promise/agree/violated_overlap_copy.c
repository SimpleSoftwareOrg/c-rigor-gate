#include <stdint.h>
struct three {
    uint32_t cells[3];
};
static void move(struct three *to, const struct three *from) {
    *to = *from;
}
uint32_t module_value(uint32_t v) {
    uint32_t cells[4] = {v, 33U, 2U, 3U};
    move((struct three *)&cells[1], (const struct three *)&cells[0]);
    return cells[1] + cells[2];
}
