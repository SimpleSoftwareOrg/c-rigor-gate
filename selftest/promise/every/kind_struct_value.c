#include <stdint.h>
extern uint32_t f(uint32_t value);
struct row { uint32_t cells[2]; };
static struct row make(uint32_t value) {
    struct row row = {{value, value}};
    return row;
}
uint32_t caller(uint32_t value) { return f(make(value % 100U).cells[0]); }
uint32_t good(uint32_t value) {
    struct row row = make(value % 100U);
    return f(row.cells[0]);
}
