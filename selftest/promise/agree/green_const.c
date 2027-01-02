#include <stdint.h>
#include <string.h>
static const char g_text[] = "abc";
static uint32_t read(const uint32_t *cell) {
    return *cell;
}
uint32_t module_value(uint32_t v) {
    uint32_t step = 32U;
    const char *place = strchr(g_text, 'b');
    char own[] = "a";
    own[0] = 'b';
    return place != NULL && *place == own[0] && "xyz"[1] == 'y' ? v + read(&step) + 1U : 0U;
}
