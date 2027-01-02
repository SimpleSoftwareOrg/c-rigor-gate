#include <stdint.h>
#include <stddef.h>
enum { EDGE_TOP = 3 + 4, EDGE_NEXT, EDGE_LOW = EDGE_TOP - 9, EDGE_WIDE = EDGE_NEXT * 2 };
struct part {
    char mark;
    long cells[EDGE_TOP - 2];
    struct {
        int left;
        uint8_t bytes[EDGE_WIDE];
    } inner[2];
    union {
        int narrow;
        long wide;
    };
};
typedef struct {
    uint8_t room[sizeof(struct part) / 8U];
} room_t;
static const struct {
    int key;
    char sign;
} g_rows[] = {[0] = {1, 2}, [EDGE_TOP - 5] = {EDGE_TOP, 3}};
static uint32_t byte_label(uint8_t small) {
    switch (small) {
    case 200 + 56:
    case -1 + 0:
        return 0U;
    case EDGE_TOP + 1:
        return 2U;
    default:
        return 1U;
    }
}
static uint32_t wide_label(uint64_t wide) {
    switch (wide) {
    case 0UL - 1UL:
    case (1UL << 40) + 1UL:
        return 0U;
    default:
        return 1U;
    }
}
static uint32_t row_sum(const uint32_t rows[EDGE_TOP + 1]) {
    return rows[0] + rows[EDGE_TOP];
}
uint32_t module_value(uint32_t v) {
    typedef int8_t small_t;
    typedef struct {
        char key;
        int value;
    } pair_t;
    enum { LOCAL_TOP = EDGE_TOP * 2 };
    pair_t pair = {1, 2};
    _Alignas(8 * 2) uint32_t rows[EDGE_TOP + 1] = {1U};
    uint8_t cells[LOCAL_TOP + sizeof(small_t)] = {0U};
    switch (v) {
    case EDGE_LOW + 100:
        pair.value = 2;
        break;
    case -EDGE_TOP:
        pair.value = 3;
        break;
    default:
        break;
    }
    uint32_t labels = byte_label((uint8_t)v) + wide_label(v) - (v == 8U ? 1U : 0U);
    uint32_t sizes = (uint32_t)(sizeof cells + sizeof(room_t) + offsetof(struct part, cells[1])) - 15U - 16U - (uint32_t)(sizeof(struct part) / 8U);
    return v + 21U + labels + sizes + row_sum(rows) + (uint32_t)pair.value + (uint32_t)g_rows[2].key;
}
