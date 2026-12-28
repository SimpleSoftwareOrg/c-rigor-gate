#ifndef CORE_H
#define CORE_H

#include <stdint.h>

__attribute__((warn_unused_result))
int32_t core_add(int32_t a, int32_t b);
__attribute__((warn_unused_result))
int32_t core_sign(int32_t value);

#endif
