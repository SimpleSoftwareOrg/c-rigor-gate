#include <stdint.h>
extern uint32_t f(uint32_t value);
struct pair { uint32_t left; uint32_t right; };
static void both(struct pair *first, struct pair *second, const struct pair *from) { *first = *second = *from; }
uint32_t caller(void) {
    struct pair pairs[3] = {{5U, 6U}, {0U, 0U}, {0U, 0U}};
    both(&pairs[1], &pairs[2], &pairs[0]);
    return f(pairs[1].left);
}
uint32_t good(void) { return f(5U); }
