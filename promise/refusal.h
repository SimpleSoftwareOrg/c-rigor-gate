/* The first place where the prover and the compiler would read the same text as two programs (docs/promise.md, "One text, one program").
 * A refusal is a result (verdict `refused`), not an error of the runner: it names a file, a line, what stands there and what to write. */
#ifndef PROMISE_REFUSAL_H
#define PROMISE_REFUSAL_H

#include "limits.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* A new kind needs a text in refusal.c and a fixture with a caller that holds it: `selftest/promise/every/kind_bit_field.c` for
 * REFUSE_BIT_FIELD (selftest/promise.sh asks for both). */
typedef enum {
    REFUSE_GENERIC = 0,
    REFUSE_BIT_FIELD,
    REFUSE_SIZEOF,
    REFUSE_ALIGNOF,
    REFUSE_DIGRAPH,
    REFUSE_LITERAL_PREFIX,
    REFUSE_SELF_ASSIGNMENT,
    REFUSE_ORDER,
    REFUSE_ENUM,
    REFUSE_ENUM_CONSTANT,
    REFUSE_BODY,
    REFUSE_ATTRIBUTE,
    REFUSE_LIBRARY,
    REFUSE_PROTOTYPE,
    REFUSE_FLOAT_STEP,
    REFUSE_ADDRESS,
    REFUSE_CONST,
    REFUSE_VIEW,
    REFUSE_UNION,
    REFUSE_LINK,
    REFUSE_OVERRUN,
    REFUSE_ARRAY_PARAMETER,
    REFUSE_FIXED_FLOAT,
    REFUSE_FROZEN,
    REFUSE_LASTING_LITERAL,
    REFUSE_LITERAL_LIFE,
    REFUSE_JUMPED_OVER,
    REFUSE_ESCAPE,
    REFUSE_RANGE,
    REFUSE_HEADER_BODY,
    REFUSE_COPY_CHAIN,
    REFUSE_STRANGE_TYPE,
    REFUSE_TWO_ALIGNMENTS,
    REFUSE_LOST_ALIGNMENT,
    REFUSE_VALUE_TWICE,
    REFUSE_VALUE_AFTER_NAME,
    REFUSE_NO_BRACES,
    REFUSE_ONE_CHOICE,
    REFUSE_UNEVEN_UNION,
    REFUSE_UNION_TAIL,
    REFUSE_ATOMIC,
    REFUSE_STRUCT_NAME,
    REFUSE_FUNCTION_NAME,
    REFUSE_BUILD_TIME,
    REFUSE_TWO_TEXTS,
    REFUSE_TWO_READINGS,
    REFUSE_OTHER_KIND,
    REFUSE_OTHER_TYPE,
    REFUSE_OTHER_WORD,
    REFUSE_OTHER_CAST,
    REFUSE_VALUE_OF_CHANGE,
    REFUSE_COMMA,
    REFUSE_STRUCT_VALUE,
    REFUSE_CHOICE,
    REFUSE_OWN_WORDS,
    REFUSE_WORDS_CHANGE,
    REFUSE_UNSEEN_NUMBER,
    REFUSE_OBJECT_NUMBER,
    REFUSE_UNKNOWN,
    REFUSE_KINDS
} promise_refusal_kind_t;

typedef struct {
    bool active;
    uint32_t line;
    char file[PROMISE_PATH_MAX];
    const char *rule;
    const char *instead;
    char what[PROMISE_REASON_MAX];
} promise_refusal_t;

/* Where a refusal stands: a place in the text of one unit (tree.h). */
typedef struct {
    uint32_t unit;
    size_t offset;
} promise_refusal_place_t;

/* `place` is NULL when no single place stands for the refusal: then it is about the whole program. */
typedef void (*promise_refusal_visit_fn)(void *ctx, const promise_refusal_place_t *place, promise_refusal_kind_t kind);

void promise_refusal_reset(void);

const promise_refusal_t *promise_refusal(void);

/* From here on every refusal goes to `visit`, and promise_refusal() stays as it is. NULL ends this. */
void promise_refusal_visit(promise_refusal_visit_fn visit, void *ctx);

bool promise_refusal_visited(void);

/* How many refusals there were so far, kept or not. */
uint32_t promise_refusal_count(void);

/* The only way to refuse. `name` may be NULL: the word or the function that the refusal is about. Only the first refusal is kept. */
void promise_refuse(promise_refusal_kind_t kind, const promise_refusal_place_t *place, const char *file, uint32_t line, const char *name);

/* One line with the rule of every kind that this run has refused, or nothing. */
void promise_refusal_print_rules(void);

#endif
