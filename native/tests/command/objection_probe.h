#ifndef RIGOR_OBJECTION_PROBE_H
#define RIGOR_OBJECTION_PROBE_H

#include "command.h"

extern const struct option_parser objection_probe_parser;
bool objection_probe_run(struct command *command, int *exit_code);

#endif
