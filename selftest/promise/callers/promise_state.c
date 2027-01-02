#include <stdint.h>
extern uint32_t f(uint32_t value);
extern void set_promise_state(uint32_t value);
extern uint32_t peek_promise_state(void);
void caller(void) {
    set_promise_state(5U);
    (void)f(1U);
    (void)f(peek_promise_state());
}
