#include <stdint.h>
#include <string.h>
struct entry {
    char tag;
    uint32_t value;
};
static uint32_t take(struct entry entry) {
    return entry.value;
}
uint32_t module_value(uint32_t v) {
    struct entry left = {1, v};
    struct entry right;
    (void)memset(&right, 0, sizeof right);
    (void)memcpy(&right, &left, sizeof right);
    uint32_t bytes[1];
    (void)memcpy(bytes, &right.value, sizeof bytes);
    return take(right) + bytes[0] - v + 33U;
}
