#include <stdint.h>
extern uint32_t f(uint32_t value);
struct part {
    struct {
        uint8_t mark;
        uint32_t cell;
    } *inner;
};
uint32_t caller(const struct part *part) {
    return f(part == 0 ? 5U : 6U);
}
