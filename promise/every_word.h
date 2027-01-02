/* Rules for each word of a text, the words of its headers too. They need no syntax tree and no knowledge of a type:
 * - in one list of values, a value without a name may not stand after one with a name: the prover may put it into another place;
 * - `_Atomic` may not stand anywhere: it can change the size and the alignment of a type, and the prover does not follow it;
 * - `NAME_given` and `NAME_got` of a promise are the tags of its two structs and nothing else, so a comparison of two promises may treat
 *   these words as the structs. */
#ifndef PROMISE_EVERY_WORD_H
#define PROMISE_EVERY_WORD_H

#include "limits.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The promised functions; `count` is 0 for a source of the module. */
typedef struct {
    char (*items)[PROMISE_NAME_MAX];
    uint32_t count;
} promised_names_t;

/* `word` is the tag of one of the two structs of the promise `name`. */
bool every_word_is_struct_of(const char *name, const char *word, size_t length);

/* Returns false with *error only when the text cannot be read. What it finds is in promise_refusal(). */
bool every_word_check(const char *text, size_t length, const char *shown_path, const promised_names_t *names, const char **error);

#endif
