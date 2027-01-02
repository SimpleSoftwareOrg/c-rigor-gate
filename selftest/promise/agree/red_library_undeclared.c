#include <stdint.h>
extern int isdigit(int character);
uint32_t module_value(uint32_t v) {
    return isdigit('a') == 0 ? v + 33U : 0U;
}
