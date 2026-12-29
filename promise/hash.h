#ifndef PROMISE_HASH_H
#define PROMISE_HASH_H

#include <stddef.h>

void promise_sha256_hex(const unsigned char *data, size_t length, char out[65]);

#endif
