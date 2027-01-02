/* `requires` and `ensures` judge a module, so they stand on the file of the promise alone: with a function or an object from outside, the
 * module would say itself what is right (docs/promise.md, "The words of a promise"). */
#ifndef PROMISE_OWN_WORDS_H
#define PROMISE_OWN_WORDS_H

#include "limits.h"
#include "refusal.h"

#include <stdbool.h>
#include <stdint.h>

typedef void (*own_words_report_t)(uint32_t node, promise_refusal_kind_t kind, const char *name);

/* The promises `names` in the first `unit_count` texts. */
typedef struct {
    char (*names)[PROMISE_NAME_MAX];
    uint32_t count;
    uint32_t unit_count;
} own_words_t;

/* False: a table is full. */
bool own_words_check(const own_words_t *words, own_words_report_t report, const char **error);

#endif
