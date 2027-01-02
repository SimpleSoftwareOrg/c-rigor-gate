/* Values that C leaves partly open and that the prover would fix: the size of what `memcmp` returns, the bits of a NaN, and whether two
 * pointers into different objects may be equal (docs/promise.md, "One text, one program").
 * In the text for the prover each such value goes through a function that keeps what C fixes and leaves the rest free. */
#ifndef PROMISE_OPEN_VALUES_H
#define PROMISE_OPEN_VALUES_H

#include "limits.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Marks the open values in the body of one function. */
bool open_values_mark(uint32_t function, const char **error);

/* The number of bytes of a copy: whole objects of the type that `[from, end)` points to, or, without that text, whole pointers. */
bool open_values_whole(uint32_t size_argument, uint32_t from, uint32_t end, const char **error);

/* The number of bytes of a copy or a fill: not more than the object whose text is `[from, end)`. */
bool open_values_inside(uint32_t size_argument, uint32_t from, uint32_t end, const char **error);

/* Declares the functions at the begin of each changed text. */
bool open_values_declare(const char **error);

/* Whether two objects of the program, one of them without a name, may have one address. */
bool open_values_shared(void);

/* The bodies of the functions. */
const char *open_values_bodies(bool shared, size_t *length);

/* Writes the bodies of the functions into a file that the prover reads too (sources.h), when a text uses them. */
bool open_values_write_model(const char **error);

void open_values_cleanup(void);

#endif
