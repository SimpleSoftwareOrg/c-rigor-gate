#include "core.h"

int32_t core_add(int32_t a, int32_t b) { return a + b; }

enum core_order core_sign(int32_t value) {
    if (value < 0) {
        return CORE_BELOW;
    }
    if (value > 0) {
        return CORE_ABOVE;
    }
    return CORE_SAME;
}

enum core_status core_parse_hdr(int32_t word, struct core_hdr *out) {
    if (word < 0) {
        return CORE_REFUSED;
    }
    out->version = word;
    return CORE_OK;
}
