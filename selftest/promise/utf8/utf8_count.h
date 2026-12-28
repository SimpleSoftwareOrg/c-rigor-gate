#ifndef SELFTEST_PROMISE_UTF8_COUNT_H
#define SELFTEST_PROMISE_UTF8_COUNT_H

#include <stddef.h>
#include <stdint.h>

/* Counts UTF-8 code point start bytes (bytes whose top two bits are not 10) in bytes[0..len-1],
 * working on 8-byte blocks at a time. */
size_t utf8_count_fast(const uint8_t *bytes, size_t len);

#endif
