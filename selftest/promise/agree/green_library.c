#include <stdint.h>
#include <string.h>
static uint32_t length(const char *text) {
    return (uint32_t)strlen(text);
}
uint32_t module_value(uint32_t v) {
    char text[40] = "0123456789abcdef";
    (void)strcat(text, "0123456789abcdefg");
    const char *found = strchr(text, 'g');
    return found != NULL && found[1] == 0 && strcmp(text, "1") < 0 ? v + length(text) : 0U;
}
