#include "utf8_count_buggy.h"

#include <string.h>

static size_t utf8_count_word(uint64_t word) {
    uint64_t lead = (~word | (word << 1U)) & 0x8080808080808080ULL;
    return (size_t)(((lead >> 7U) * 0x0101010101010101ULL) >> 56U);
}

size_t utf8_count_fast_buggy(const uint8_t *bytes, size_t len) {
    size_t count = 0U;
    size_t i = 0U;
    while (len - i >= 8U) {
        uint64_t word = 0U;
        memcpy(&word, bytes + i, sizeof word);
        count += utf8_count_word(word);
        i += 8U;
    }
    for (; i + 1U < len; i++) {
        if ((bytes[i] & 0xC0U) != 0x80U) {
            count++;
        }
    }
    return count;
}
