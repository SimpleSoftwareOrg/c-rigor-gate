#include <stdint.h>
static const char g_name[6] = {'t', 'h', 'r', 'e', 'w', '\0'};
static const char *pick(uint32_t v) {
    return v > 50U ? "three" : "two";
}
uint32_t module_value(uint32_t v) {
    return pick(v) == g_name ? 0U : v + 33U;
}
