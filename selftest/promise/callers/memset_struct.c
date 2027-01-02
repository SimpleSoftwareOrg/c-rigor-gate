#include <stdint.h>
#include <string.h>
struct plain { uint32_t left; uint32_t right; };
extern uint32_t f(uint32_t value);
void caller(void) {
    struct plain item;
    memset(&item, 0, sizeof item);
    (void)f(item.left + 1U);
}
