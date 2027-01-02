#include <stdint.h>
#include <stddef.h>
struct part {
    uint8_t mark;
    uint8_t cell;
};
enum { ctest_offset_0 = 1 };
uint32_t module_value(uint32_t v) {
    return v + 31U + (uint32_t)offsetof(struct part, cell) + (uint32_t)ctest_offset_0;
}
