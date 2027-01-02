#include <stdint.h>
uint32_t f(uint32_t value);
static uint32_t same(uint32_t value) { return value; }
__attribute__((noinline)) uint32_t with_attribute(uint32_t value) { return f(value); }
uint32_t (*gives_function(uint32_t value))(uint32_t) { (void)f(value); return same; }
uint32_t (in_parentheses)(uint32_t value) { return f(value); }
uint32_t known(uint32_t value) { return f(value % 100U); }
