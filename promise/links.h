/* One name, one declaration (docs/promise.md, "One text, one program"): a function or a variable that two files share has the same types,
 * the same const and the same other words in both, or the compiler builds on something that the other file does not keep. */
#ifndef PROMISE_LINKS_H
#define PROMISE_LINKS_H

#include "views.h"

/* Looks at every function and variable of the sources that has a name for other files. */
bool links_check(views_report_t report, const char **error);

#endif
