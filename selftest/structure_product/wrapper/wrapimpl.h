#ifndef WRAPIMPL_H
#define WRAPIMPL_H

#include <stdint.h>

__attribute__((warn_unused_result))
static int wrap_twice(int v)
{
    return v * 2;
}

__attribute__((warn_unused_result))
int32_t wrap_sum(int32_t a, int32_t b)
{
    return wrap_twice(a) + b;
}

#endif
