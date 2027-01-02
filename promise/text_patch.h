/* Changes to the text that the prover reads, never to the text that the compiler reads (docs/promise.md, "One text, one program").
 * A struct literal that is assigned gets a temporary object, as the compiler gives it one. A value that C leaves partly open goes through a
 * function of `open_values.h` that keeps only the part that C fixes. What C leaves undefined gets a form that the prover checks
 * (`open_places.h`), and an alignment that is the name of a type becomes a number (`alignments.h`).
 * All places are places in the text that was read; the changes are made together, at the end. */
#ifndef PROMISE_TEXT_PATCH_H
#define PROMISE_TEXT_PATCH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* What stands at a place: `before`, then the text from `copy_from` to `copy_end`, then `after`.
 * `takes`: so many signs of the operator that comes next are taken away, 0 for none. `keeps_sign`: the first of them comes between
 * `before` and `after`. */
typedef struct {
    uint32_t unit;
    uint32_t offset;
    const char *before;
    const char *after;
    uint32_t copy_from;
    uint32_t copy_end;
    uint32_t takes;
    bool keeps_sign;
} text_change_t;

void text_patch_reset(void);

/* What begins at a place: the changes of one place stand in the order of the calls. */
bool text_patch_open(const text_change_t *change, const char **error);

/* What ends at a place: the changes of one place stand in the reverse order of the calls. */
bool text_patch_close(const text_change_t *change, const char **error);

/* A temporary object for the struct literal at `offset`; twice is once. */
bool text_patch_temporary(uint32_t unit, uint32_t offset, const char **error);

bool text_patch_needed(uint32_t unit);

/* Some change stands between two places of a unit. */
bool text_patch_between(uint32_t unit, uint32_t begin, uint32_t end);

/* Unit 0 is the promise; the text is changed in place. */
bool text_patch_apply(uint32_t unit, char *text, size_t *length, size_t capacity, const char **error);

/* The sources of the module, each into a temporary file of its own. */
bool text_patch_sources(const char **error);

void text_patch_cleanup(void);

#endif
