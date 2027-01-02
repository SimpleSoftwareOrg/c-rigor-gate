#include <stdint.h>
#include "selftest/promise/every/own_header.h"
extern uint32_t f(uint32_t value);
uint32_t caller(void) {
    return f(OWN_STEP);
}
