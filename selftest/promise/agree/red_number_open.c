#include <stdint.h>
uint32_t module_value(uint32_t v) {
    uint32_t rows[2] = {1U, 2U}, cells[sizeof(rows) / 4U] = {1U};
    return v + 30U + rows[1] + cells[0];
}
