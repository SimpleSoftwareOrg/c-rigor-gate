#include <stdint.h>
#include <stdio.h>
uint32_t module_value(uint32_t v) {
    char text[4];
    return snprintf(text, sizeof text, "%u", 10U) == 2 ? v + 33U : 0U;
}
