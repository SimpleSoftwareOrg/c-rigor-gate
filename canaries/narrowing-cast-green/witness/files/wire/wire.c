#include "wire.h"

#include "rt/conv.h"

uint16_t wire_len16(size_t len, uint16_t fallback) {
    uint16_t n;
    enum conv_status status = conv_size_to_u16(len, &n);
    if (status == CONV_OK) {
        return n;
    }
    return fallback;
}
