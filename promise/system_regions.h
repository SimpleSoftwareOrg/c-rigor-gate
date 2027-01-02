/* Takes the flag 3 from each line marker of a text that leads to no text of a header (system_text.h). All later readers of the text trust
 * the flag. A header also has to stand where `#include` can stand: between two complete declarations, never inside one. */
#ifndef PROMISE_SYSTEM_REGIONS_H
#define PROMISE_SYSTEM_REGIONS_H

#include <stddef.h>

/* The length stays the same, and so does every place in the text. */
void system_regions_settle(char *text, size_t length);

/* A file outside of the folders of the compiler and of the sysroot that a line marker called a header of the system, in any text since the
 * start of the run, or NULL. Such a text gets no verdict. */
const char *system_regions_claimed(void);

#endif
