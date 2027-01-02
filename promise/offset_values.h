/* `offsetof` is a number that the prover and the compiler work out, each by itself, and the syntax tree does not hold the answer of the compiler.
 * So the compiler is asked again at the end of the same text, in an enum of the runner: `enum { ctest_offset_0 = offsetof(struct row, cells[2]) }`.
 * The prover then reads the compiler's number, and gives no answer when its own is another one (docs/promise.md, "The C that a proof may hold").
 * Only a question that means the same at the end of a file is asked: one struct, union or typedef that is declared once and outside of every
 * function, its members, and numbers as indexes. Every other offsetof has no value here and is refused. */
#ifndef PROMISE_OFFSET_VALUES_H
#define PROMISE_OFFSET_VALUES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void offset_values_reset(void);

typedef struct {
    char *text;
    size_t length;
    size_t capacity;
} asked_text_t;

/* Adds the questions of a unit to its text. The length stays as it is when there are none. */
bool offset_values_ask(uint32_t unit, asked_text_t *text, const char **error);

/* The compiler cannot read the questions: every offsetof of the unit is then without a value. */
void offset_values_forget(uint32_t unit);

/* Reads the answers from the tree of the unit, which begins at `first`. False: not one for each question, or one at another place. */
bool offset_values_read(uint32_t unit, uint32_t first, const char **error);

bool offset_values_known(uint32_t unit, uint32_t offset);

/* Gives the prover the numbers of the compiler. */
bool offset_values_mark(const char **error);

#endif
