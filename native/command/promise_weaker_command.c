#include "promise_weaker_command.h"

#include "approval_options.h"
#include "gate_report.h"
#include "promise_weaker_judge.h"

enum { MANIFEST, OUT, APPROVALS, ALLOWED, HUMANS, REPOSITORY, HEAD, OPTIONS };

static const struct option_spec options[] = {
    {"--manifest", OPTION_VALUE, 1, true},      {"--out", OPTION_VALUE, 1, false},
    {"--approvals", OPTION_VALUE, 1, false},    {"--allowed-signers", OPTION_VALUE, 1, false},
    {"--human-signers", OPTION_VALUE, 1, false}, {"--repo", OPTION_VALUE, 1, false},
    {"--head", OPTION_VALUE, 1, false}};

static const struct option_parser parser = {"rigor promise-weaker",
                                            "usage: rigor promise-weaker [-h] --manifest MANIFEST [--out OUT]\n"
                                            "                            [--approvals APPROVALS]\n"
                                            "                            [--allowed-signers ALLOWED_SIGNERS]\n"
                                            "                            [--human-signers HUMAN_SIGNERS]\n"
                                            "                            [--repo REPO] [--head HEAD]\n",
                                            options, OPTIONS};

static bool run(struct command *command, int *exit_code)
{
    struct json_value *promises = NULL;
    struct approval_set approvals;
    struct approval_options from = {command_option(command, APPROVALS), command_option(command, ALLOWED),
                                    command_option(command, HUMANS), command_option(command, REPOSITORY),
                                    command_option(command, HEAD)};
    const struct approval_set *loaded = command_option(command, APPROVALS) != NULL ? &approvals : NULL;
    gate_report_start(command, "promise-weaker", command_option(command, OUT));
    return judge_read_json(&command->context, command_option(command, MANIFEST), &promises) &&
           approval_options_load(command, from, &approvals) &&
           promise_weaker_decide(&command->context, promises, loaded) && gate_report_finish(command, exit_code);
}

const struct command_entry promise_weaker_command = {"promise-weaker", NULL, &parser, NULL, run};
