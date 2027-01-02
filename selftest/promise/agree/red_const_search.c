#include <stdint.h>
#include <string.h>
static const char g_text[] = "abc";
uint32_t module_value(uint32_t v) {
    char *place = strchr(g_text, 'b');
    return place == NULL ? 0U : v + 33U;
}
