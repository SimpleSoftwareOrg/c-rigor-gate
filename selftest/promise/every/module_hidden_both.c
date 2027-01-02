#include <stdint.h>
uint32_t f(uint32_t value);
uint32_t step(uint32_t value);
struct steps { uint32_t (*one)(uint32_t value); uint32_t (*two)(uint32_t value); };
static const struct steps g_steps = {
    f,
    step };
void set(struct steps *steps) {
    steps->one = f;
    steps->two = step;
}
uint32_t near(uint32_t value) { return g_steps.one(value) + step(5U); }
