#include <stdint.h>
extern uint32_t f(uint32_t value);
struct item { uint8_t kind; _Alignas(32) const uint8_t *place; };
uint32_t caller(const struct item item) { return f(item.place == 0 ? 5U : 6U); }
