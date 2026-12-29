#ifndef RIGOR_PROMISES_OUTPUT_H
#define RIGOR_PROMISES_OUTPUT_H

#include "command.h"
#include "promises_report.h"

struct text promises_display_text(struct arena *arena, struct text value, bool keep_lines);
bool promises_write_json(struct command *command, const struct promise_report *report, const char *path);
bool promises_print_text(struct command *command, const struct promise_report *report);
bool promises_write_markdown(struct command *command, const struct promise_report *report, const char *path);

#endif
