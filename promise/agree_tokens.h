/* Words and signs that the prover and the compiler read differently, and that a syntax tree does not always show
 * (they may stand in the bound of an array or in the type of a cast): `_Generic`, bit-fields, `sizeof` of an expression. */
#ifndef PROMISE_AGREE_TOKENS_H
#define PROMISE_AGREE_TOKENS_H

#include <stdbool.h>
#include <stddef.h>

/* Returns false with *error only when the text cannot be read. What it finds is in promise_refusal(). */
bool promise_agree_tokens(const char *text, size_t length, const char *shown_path, const char **error);

#endif
