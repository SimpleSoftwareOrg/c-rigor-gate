#ifndef SELFTEST_PROMISE_UTF8_COUNT_BUGGY_H
#define SELFTEST_PROMISE_UTF8_COUNT_BUGGY_H

#include <stddef.h>
#include <stdint.h>

/* Same as utf8_count_fast with one planted fault: the tail loop stops one byte short in the last block. */
size_t utf8_count_fast_buggy(const uint8_t *bytes, size_t len);

#endif
