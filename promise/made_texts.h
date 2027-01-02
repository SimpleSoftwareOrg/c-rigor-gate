/* Texts that no one wrote: a tool makes them up.
 * - `__func__` and its relatives: the prover has the name of the function for all of them, the compiler the whole prototype for one. And the
 *   compiler may store such a text together with another one in quotes.
 * - the date and the time of the build: the prover reads those of its own text, the library has others. The preprocessor leaves no word of
 *   them, only the text, so its form counts.
 * No tree shows all of them: one may stand in the size of an array or of a type. So the words count, wherever a proof can reach them. */
#ifndef PROMISE_MADE_TEXTS_H
#define PROMISE_MADE_TEXTS_H

#include <stdbool.h>
#include <stdint.h>

/* Finds such texts in all units of tree.h. Returns false with *error when a text cannot be read or a table is full. */
bool made_texts_collect(const char **error);

/* Refuses such a text in this function, from its first word to the end of its body. */
void made_texts_check(uint32_t function);

/* Refuses such a text outside of every body: a type, an object or a constant there is for all functions. */
void made_texts_check_outside(void);

#endif
