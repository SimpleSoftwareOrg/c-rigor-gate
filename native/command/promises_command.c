#include "promises_command.h"

#include "cli.h"
#include "git_objects.h"
#include "promises_compared.h"
#include "promises_output.h"
#include "promises_report.h"
#include "promises_result.h"

enum { BASE, HEAD, REPOSITORY, OUT, RESULT, COMPARED, MARKDOWN, OPTIONS };

static const struct option_spec options[] = {{"--base", OPTION_VALUE, 1, true},
                                             {"--head", OPTION_VALUE, 1, true},
                                             {"--repo", OPTION_VALUE, 1, false},
                                             {"--out", OPTION_VALUE, 1, false},
                                             {"--result", OPTION_VALUE, 1, false},
                                             {"--compared", OPTION_VALUE, 1, false},
                                             {"--markdown", OPTION_VALUE, 1, false}};

static const struct option_parser parser = {"rigor promises",
                                            "usage: rigor promises [-h] --base REV --head REV [--repo DIR] [--out FILE]\n"
                                            "                      [--result FILE] [--compared FILE] [--markdown FILE]\n",
                                            options, OPTIONS};

static bool read_report(struct command *command, struct git *git, struct promise_report *report)
{
    struct git_entries base_tree;
    struct git_entries head_tree;
    if (!git_resolve_commit(git, command_option(command, BASE), &report->base) ||
        !git_resolve_commit(git, command_option(command, HEAD), &report->head) ||
        !git_list_tree(git, report->base, &base_tree) || !git_list_tree(git, report->head, &head_tree)) {
        return false;
    }
    struct promise_build_inputs inputs = {command_arena(command), git, &base_tree, &head_tree, report->base, report->head};
    return promises_report_build(&inputs, report);
}

static bool run(struct command *command, int *exit_code)
{
    struct arena *arena = command_arena(command);
    const char *repository = options_has(&command->options, REPOSITORY) ? command_option(command, REPOSITORY) : ".";
    struct git git = {arena, command_failure(command), repository};
    struct promise_report report;
    if (!read_report(command, &git, &report)) {
        return false;
    }
    if (options_has(&command->options, RESULT) &&
        !promises_result_apply(arena, command_failure(command), command_option(command, RESULT), &report)) {
        return false;
    }
    if (options_has(&command->options, COMPARED) &&
        !promises_compared_apply(arena, command_failure(command), command_option(command, COMPARED), &report)) {
        return false;
    }
    *exit_code = EXIT_PASS;
    return promises_write_json(command, &report, command_option(command, OUT)) &&
           promises_write_markdown(command, &report, command_option(command, MARKDOWN)) &&
           promises_print_text(command, &report);
}

const struct command_entry promises_command = {"promises", NULL, &parser, NULL, run};
