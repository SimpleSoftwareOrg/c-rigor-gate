#include <stdint.h>
extern uint32_t f(uint32_t value);
struct row { uint32_t cells[2]; };
uint32_t caller(const struct row *from) {
    struct row left = {{0U, 0U}};
    const uint32_t *cells = (left = *from).cells;
    left.cells[0] = 0U;
    return f(cells[0]);
}
static uint32_t take(const struct row *from) {
    struct row left = {{0U, 0U}};
    return (left = *from).cells[0];
}
uint32_t caller_helper(const struct row *from) { return f(take(from) % 100U); }
uint32_t caller_argument(const struct row *from) {
    struct row left = {{0U, 0U}};
    return f((left = *from).cells[0] % 100U);
}
uint32_t good(uint32_t value) {
    struct row from = {{value % 100U, 0U}};
    struct row left = {{0U, 0U}};
    left = from;
    return f(left.cells[0]);
}
