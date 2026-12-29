#ifndef RIGOR_OBJECTION_COMMAND_H
#define RIGOR_OBJECTION_COMMAND_H

#include "command.h"

struct objection_request {
    const char *repository;
    const char *head;
    const char *witness;
    const char *objection;
    const char *ledger;
    const char *work;
    const char *out;
    const char *base;
    const char *product;
    const char *task;
    const char *caller;
};

bool objection_execute(struct command *command, const struct objection_request *request, int *exit_code);
extern const struct command_entry objection_command;

#endif
