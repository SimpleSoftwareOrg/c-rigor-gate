#include <stdint.h>
static const char *const g_long = "module value";
static const char *const g_short = "value";
uint32_t module_value(uint32_t v) {
    return g_long + 7 == g_short ? 0U : v + 33U;
}
