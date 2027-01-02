#include <stdint.h>
struct three {
    uint32_t cells[3];
};
static void move(struct three *to, const struct three *from) {
    *to = *from;
}
uint32_t module_value(uint32_t v) {
    struct three both[2] = {{{v, 33U, 2U}}, {{0U, 0U, 0U}}};
    move(&both[1], &both[0]);
    move(&both[1], &both[1]);
    return both[1].cells[0] + both[1].cells[1];
}
