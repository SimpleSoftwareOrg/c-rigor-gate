/* How a check puts a function of the runner around a part of an expression, in the text for the prover only (text_patch.h).
 * The functions are in open_values.h. */
#ifndef PROMISE_TEXT_MARKS_H
#define PROMISE_TEXT_MARKS_H

#include "text_patch.h"

#include <stdbool.h>
#include <stdint.h>

void text_marks_reset(void);

/* Some text calls a function of the runner. */
bool text_marks_used(void);

void text_marks_use(void);

text_change_t text_marks_at(uint32_t node, uint32_t offset, const char *before);

/* `before`, the node, `after`. */
bool text_marks_wrap(uint32_t node, const char *before, const char *after, const char **error);

/* `before` and `after` stand around the text of the node itself once more: `{"typeof(", ") name = ("}` in front of it. */
typedef struct {
    const char *before;
    const char *after;
} text_frame_t;

bool text_marks_copy_before(uint32_t node, uint32_t copied, text_frame_t frame, const char **error);

bool text_marks_copy_after(uint32_t node, uint32_t copied, text_frame_t frame, const char **error);

/* Takes away the next sign at `offset` and puts `text` there. */
bool text_marks_sign(uint32_t node, uint32_t offset, const char *text, const char **error);

#endif
