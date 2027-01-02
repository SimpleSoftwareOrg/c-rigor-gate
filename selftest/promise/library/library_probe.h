/* Values of the C library that the prover must allow (selftest/promise.sh, docs/promise.md). `five` is 5, which the compiler cannot know. */
#ifndef SELFTEST_PROMISE_LIBRARY_PROBE_H
#define SELFTEST_PROMISE_LIBRARY_PROBE_H

#include <stdint.h>

union double_bits {
    double number;
    int64_t bits;
};

union float_bits {
    float number;
    int32_t bits;
};

static inline int64_t bits_of(double number)
{
    union double_bits view = {number};
    return view.bits;
}

static inline double number_of(int64_t bits)
{
    union double_bits view = {0.0};
    view.bits = bits;
    return view.number;
}

static inline int64_t float_bits_of(float number)
{
    union float_bits view = {number};
    return view.bits;
}

static inline float float_of(int32_t bits)
{
    union float_bits view = {0.0F};
    view.bits = bits;
    return view.number;
}

#endif
