/* The words and strings of a construct that gives a name to a symbol: an assembler name or text, an alias, a weak reference, an indirect
 * function and the pragmas for them. A call of such a name may be a call of a promised function, and no text of a call shows it. */
#ifndef PROMISE_SOURCE_BINDING_H
#define PROMISE_SOURCE_BINDING_H

#include "source_lex.h"

#include <stdbool.h>
#include <stddef.h>

typedef enum {
    BINDING_OTHER = 0,
    BINDING_PROMISED,
    BINDING_UNREADABLE
} binding_t;

typedef struct {
    bool (*is_promised)(void *ctx, const char *word, size_t length);
    void *ctx;
} binding_names_t;

/* `after` stands behind the word `asm`, `statement` at the start of the declaration or statement that holds it. */
binding_t binding_of_asm(const src_lex_t *after, const src_lex_t *statement, const src_tok_t *word, const binding_names_t *names);

bool binding_attribute_word(const char *name, size_t length);

/* `after` stands behind the name of the attribute. */
binding_t binding_of_attribute(const src_lex_t *after, const src_lex_t *statement, const binding_names_t *names);

/* The text of a pragma without the word `pragma`. */
binding_t binding_of_pragma(const char *text, size_t length, const binding_names_t *names);

#endif
