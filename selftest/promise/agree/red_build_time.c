#include <stdint.h>
static const char g_built[] = "at 12:30:07";
uint32_t module_value(uint32_t v) {
    return v + (g_built[10] == '7' ? 33U : 34U);
}
