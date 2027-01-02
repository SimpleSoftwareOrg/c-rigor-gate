/* Which literals of C the prover and the compiler read as the same characters (docs/promise.md, "One text, one program"). */
#ifndef PROMISE_ESCAPES_H
#define PROMISE_ESCAPES_H

#include <stdbool.h>
#include <stddef.h>

/* `text` is one literal with its prefix and its quotes. False for an octal escape with another digit right after it, which the prover takes
 * in, for an escape that C does not name, and for a prefix together with a character that is not ASCII. */
bool escapes_plain(const char *text, size_t length);

#endif
