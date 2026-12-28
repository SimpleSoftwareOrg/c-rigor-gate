#ifndef RET_BAD_H
#define RET_BAD_H

#include <stdbool.h>
#include <stdint.h>

enum ret_status { RET_OK, RET_FULL };
struct ret_late { int32_t count; enum ret_status status; };

__attribute__((warn_unused_result))
bool ret_put(int32_t *slot, int32_t value);
__attribute__((warn_unused_result))
struct ret_late ret_count(const int32_t *slot);
__attribute__((warn_unused_result))
int32_t ret_take(int32_t *slot);

#endif
