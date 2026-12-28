#ifndef KV_LOOSE_H
#define KV_LOOSE_H

#include <stdint.h>

enum kv_loose_status { KV_LOOSE_OK, KV_LOOSE_FULL };

int32_t kv_loose_put(int32_t *slot, int32_t value);

#endif
