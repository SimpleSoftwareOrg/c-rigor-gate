#ifndef RET_H
#define RET_H

#include <stdbool.h>
#include <stdint.h>

enum ret_status { RET_OK, RET_FULL };
struct ret_total { enum ret_status status; int32_t count; };

__attribute__((warn_unused_result))
enum ret_status ret_put(int32_t *slot, int32_t value);
__attribute__((warn_unused_result))
struct ret_total ret_count(const int32_t *slot);
__attribute__((warn_unused_result))
int32_t ret_value(const int32_t *slot);
__attribute__((warn_unused_result))
bool ret_is_empty(const int32_t *slot);

#endif
