#include "low/low.h"
#include "rt/conv.h"

uint8_t low_by_the_gate(uint64_t value) {
    return conv_low_u8(value);
}

uint8_t low_by_hand(uint64_t value) {
    return (uint8_t)value;
}
