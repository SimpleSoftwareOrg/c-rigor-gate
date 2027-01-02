#include <stdint.h>
#include <string.h>
struct entry {
    char tag;
    uint32_t value;
};
uint32_t module_value(uint32_t v) {
    struct entry left = {1, v};
    struct entry right = left;
    return memcmp(&left, &right, sizeof left) == 0 ? v + 33U : 0U;
}
