#ifndef HOLD_H
#define HOLD_H

#include <stdint.h>

void hold_keep(const int32_t *value);
void hold_relay(const int32_t *value);

__attribute__((warn_unused_result))
int32_t hold_last(void);

#endif
