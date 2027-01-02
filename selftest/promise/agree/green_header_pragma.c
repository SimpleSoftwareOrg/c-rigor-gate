#include <linux/batadv_packet.h>
#include <stdint.h>
struct wide {
    uint8_t left;
    uint32_t right;
};
uint32_t module_value(uint32_t v) {
    return v + (uint32_t)sizeof(struct wide) + 25U;
}
