#include <stdint.h>
static const int count = 3;
enum { STEP = count + 30 };
uint32_t module_value(uint32_t v) {
    return v + STEP;
}
