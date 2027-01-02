#include <stdint.h>
#include <string.h>
struct entry {
    char tag;
    uint32_t value;
};
uint32_t module_value(uint32_t v) {
    struct entry entry = {1, v};
    uint8_t bytes[sizeof(struct entry)];
    (void)memcpy(bytes, &entry, sizeof bytes);
    return bytes[1] == 0U ? v + 33U : 0U;
}
