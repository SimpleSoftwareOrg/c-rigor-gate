/* Numbers that the compiler works out and that its syntax tree does not hold. The compiler is asked for them in a second reading of the same
 * text: at a place where the expression means the same as in its own, the text gets `enum { ctest_value_0 = (long)(EXPRESSION) };`.
 * All questions of a unit are read together, so one that the compiler cannot read leaves all of them without an answer. */
#ifndef PROMISE_COMPILER_NUMBERS_H
#define PROMISE_COMPILER_NUMBERS_H

#include "cbmc.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void compiler_numbers_reset(void);

typedef struct {
    uint32_t place;
    const char *expression;
    size_t length;
} compiler_question_t;

/* A question for the next reading, at a place of the text. `*number` is its name for compiler_number. */
bool compiler_numbers_ask(const compiler_question_t *question, uint32_t *number, const char **error);

/* Reads the unit once more with the questions since the last reading. */
bool compiler_numbers_read(const promise_opts_t *opts, uint32_t unit, const char **error);

/* False: the compiler gave no answer, or a floating number stands in the expression. */
bool compiler_number(uint32_t number, long *value);

/* The same text as in the question, in front of `before` and behind `after`, is an error for the prover when its own number is not `value`.
 * The whole has the type of `cast`. Both texts stay valid until the next tree_reset. */
bool compiler_number_frame(const char *cast, const char *value, const char **before, const char **after);

#endif
