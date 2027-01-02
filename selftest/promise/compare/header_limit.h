#ifndef SELFTEST_PROMISE_COMPARE_HEADER_LIMIT_H
#define SELFTEST_PROMISE_COMPARE_HEADER_LIMIT_H
#include <stdbool.h>
#include <stdint.h>
enum { RANGE_TOP = RANGE_NUMBER };
#define RANGE_LIMIT (RANGE_NUMBER)
static const uint32_t range_limit = RANGE_NUMBER;
static inline bool range_fits(uint32_t value) {
    return value <= RANGE_NUMBER;
}
#endif
