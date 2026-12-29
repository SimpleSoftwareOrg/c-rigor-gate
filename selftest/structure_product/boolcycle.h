#ifndef BOOLCYCLE_H
#define BOOLCYCLE_H
#include <stdbool.h>
#include <stdint.h>
enum pace { PACE_LAST, PACE_MORE };
typedef bool (*check_fn)(bool last, int32_t value);
__attribute__((warn_unused_result)) bool run_check(check_fn check, int32_t value);
__attribute__((warn_unused_result)) bool start_check(int32_t value);
#endif
