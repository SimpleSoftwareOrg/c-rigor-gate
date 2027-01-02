#include <stdint.h>
uint32_t module_value(uint32_t v) {
    char *text = "a";
    return v + 33U + (uint32_t)(text[0] - 'a');
}
