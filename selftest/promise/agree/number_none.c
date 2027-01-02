#include <stdint.h>
struct part {
    uint8_t cells[3];
};
uint32_t module_value(uint32_t v) {
    struct part part = {{1U, 2U, 3U}};
    return v + 30U + part.cells[2];
}
