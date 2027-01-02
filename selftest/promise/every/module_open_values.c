#include <stdbool.h>
#include <stdint.h>
#include <string.h>
extern uint32_t f(uint32_t value);
static const char g_first[] = "a";
static const char g_second[] = "c";
union number { double number; uint64_t bits; };
struct entry { uint8_t cells[2]; uint32_t *place; };
uint32_t good_sign(void) {
    return f(memcmp(g_first, g_second, 1U) < 0 ? 5U : 500U);
}
uint32_t bad_sign(void) {
    return f(memcmp(g_first, g_second, 1U) == -1 ? 5U : 500U);
}
uint32_t good_number(double value) {
    union number cell = {value + 1.0};
    return f(cell.number == cell.number ? 5U : 6U);
}
uint32_t bad_number(double value) {
    union number cell = {value + 1.0};
    bool quiet = cell.number == cell.number || (cell.bits & 0x8000000000000U) != 0U;
    return f(quiet ? 5U : 500U);
}
uint32_t good_places(void) {
    uint32_t cell = 5U;
    const uint32_t *place = &cell;
    return f(place == &cell ? 5U : 500U);
}
uint32_t bad_places(void) {
    const char *left = "a";
    return f(left == g_first ? 500U : 5U);
}
uint32_t good_copy(void) {
    struct entry entry = {{1U, 2U}, (uint32_t *)0};
    uint8_t from[2] = {5U, 6U};
    (void)memcpy(entry.cells, from, sizeof from);
    return f(entry.cells[1]);
}
uint32_t bad_copy(void) {
    struct entry entry = {{1U, 2U}, (uint32_t *)0};
    uint8_t from[3] = {5U, 6U, 7U};
    (void)memcpy(entry.cells, from, sizeof from);
    return f(entry.cells[1]);
}
