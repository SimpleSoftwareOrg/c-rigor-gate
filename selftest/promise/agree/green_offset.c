#include <stddef.h>
#include <stdint.h>
struct part {
    uint8_t mark;
    uint16_t cells[3];
};
typedef struct {
    uint8_t kind;
    struct part parts[2];
    union {
        uint64_t whole;
        uint8_t bytes[8];
    } word;
} row_t;
static uint8_t g_room[offsetof(row_t, word.bytes[1])];
uint32_t module_value(uint32_t v) {
    size_t at = offsetof(row_t, parts[1].cells[1]);
    uint32_t sizes = (uint32_t)(offsetof(row_t, word) + offsetof(struct part, cells[1U]) + sizeof g_room);
    return v + (uint32_t)at + sizes + (offsetof(row_t, kind) == 0U ? 0U : 200U) - 34U;
}
