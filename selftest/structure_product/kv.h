#ifndef KV_H
#define KV_H

#include <stdint.h>

enum kv_status { KV_OK, KV_FULL };

__attribute__((warn_unused_result))
int32_t kv_put(int32_t *slot, int32_t value);

#endif
