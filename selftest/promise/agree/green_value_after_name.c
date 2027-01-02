#include <stddef.h>
#include <stdint.h>
struct item {
    union {
        uint32_t word;
        uint8_t byte;
    } value;
    uint32_t steps[3];
    uint32_t rest;
};
uint32_t module_value(uint32_t v) {
    uint32_t count = 0U;
    struct item item = {.value.word = 20U, .steps = {1U, v > 5U ? 2U : 2U, 3U}, .rest = 6U};
    struct item next = {{1U}, {[1] = 0U}, .rest = 0U};
again:
    count++, count++;
    if (count < 2U) {
        goto again;
    }
    return v + item.value.word + item.steps[0] + item.steps[1] + item.steps[2] + item.rest + next.value.word + next.rest;
}
