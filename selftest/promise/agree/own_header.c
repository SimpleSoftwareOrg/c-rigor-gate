#include <stdint.h>
#include "selftest/promise/agree/own_header.h"
uint32_t module_value(uint32_t v) {
    return v + OWN_STEP;
}
