#include <stdint.h>
static const char g_name[4] = {'o', 'n', 'e', '\0'};
static const char *pick(uint32_t v) {
    return v > 50U ? "one" : "two";
}
uint32_t module_value(uint32_t v) {
    return pick(v) == g_name ? 0U : v + 33U;
}
