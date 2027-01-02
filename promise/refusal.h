/* The first place where the prover and the compiler would read the same text as two programs (docs/promise.md, "One text, one program").
 * A refusal is a result (verdict `refused`), not an error of the runner: it names a file, a line, what stands there and what to write. */
#ifndef PROMISE_REFUSAL_H
#define PROMISE_REFUSAL_H

#include "limits.h"

#include <stdbool.h>
#include <stdint.h>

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
    REFUSE_UNKNOWN
} promise_refusal_kind_t;

typedef struct {
    bool active;
    uint32_t line;
    char file[PROMISE_PATH_MAX];
    const char *rule;
    const char *instead;
    char what[PROMISE_REASON_MAX];
} promise_refusal_t;

void promise_refusal_reset(void);

const promise_refusal_t *promise_refusal(void);

/* `name` may be NULL: the word or the function that the refusal is about. Only the first refusal is kept. */
void promise_refuse(promise_refusal_kind_t kind, const char *file, uint32_t line, const char *name);

#endif
