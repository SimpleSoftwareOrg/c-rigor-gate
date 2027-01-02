#include <stdint.h>
extern uint32_t f(uint32_t value);
struct row { uint32_t cells[2]; };
uint32_t caller(uint32_t value) {
    uint8_t small = 5U;
    uint32_t wide = 5U;
    const void *at = value > 50U ? (const void *)&small : &wide;
    return f(at != 0 ? 5U : 6U);
}
uint32_t caller_member(uint32_t value) {
    struct row left = {{5U, 6U}};
    struct row right = {{7U, 8U}};
    return f((value > 50U ? left : right).cells[0]);
}
uint32_t good(uint32_t value) {
    struct row left = {{5U, 6U}};
    struct row right = {{7U, 8U}};
    struct row row = value > 50U ? left : right;
    return f(row.cells[0]);
}
