#include <linux/types.h>
#include <stdint.h>
# 1 "/sysroot/usr/include/linux/batadv_packet.h" 1 3
enum batadv_tvlv_type {
 BATADV_TVLV_GW = 0x01,
 BATADV_TVLV_DAT = 0x02,
 BATADV_TVLV_NC = 0x03,
 BATADV_TVLV_TT = 0x04,
 BATADV_TVLV_ROAM = 0x05,
 BATADV_TVLV_MCAST = 0x06,
};

#pragma pack(2)



struct batadv_bla_claim_dst {
 __u8 magic[3];
 __u8 type;
 __be16 group;
};
# 22 "red_header_pragma.c" 2
struct wide {
    uint8_t left;
    _Alignas(16) uint8_t middle;
    uint8_t right;
};
uint32_t module_value(uint32_t v) {
    return sizeof(struct wide) == 4U ? 0U : v + 33U;
}
