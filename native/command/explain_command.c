#include "explain_command.h"

#include "cli.h"
#include "native_text.h"
#include "result_rules.h"
#include "rule_texts.h"

enum { RULE, RESULT, OPTIONS };

static const struct option_spec options[] = {{"RULE", OPTION_WORDS, 1, false}, {"--result", OPTION_VALUE, 1, false}};

static const struct option_parser parser = {"rigor explain",
                                            "usage: rigor explain [-h] RULE [RULE ...]\n"
                                            "       rigor explain [-h] --result RESULT\n",
                                            options, OPTIONS};

struct explaining {
    struct command *command;
    const struct json_value *rules;
    struct buffer unknown;
};

static void add_gates(struct buffer *out, const struct json_value *gates)
{
    for (size_t i = 0; i < gates->count; i++) {
        buffer_add_string(out, i == 0 ? " (" : ", ");
        buffer_add_text(out, gates->items[i]->string);
    }
    buffer_add_string(out, ")\n");
}

static bool explain(struct explaining *explaining, const char *before, struct text rule)
{
    struct rule_text entry;
    struct buffer out;
    if (!rule_texts_find(explaining->rules, rule, &entry)) {
        buffer_add_string(&explaining->unknown, explaining->unknown.length == 0 ? "" : ", ");
        buffer_add_text(&explaining->unknown, rule);
        return true;
    }
    command_message(explaining->command, &out);
    buffer_add_string(&out, before);
    buffer_add_text(&out, rule);
    add_gates(&out, entry.gates);
    buffer_add_string(&out, "  meaning: ");
    buffer_add_text(&out, entry.meaning);
    buffer_add_string(&out, "\n  repair: ");
    buffer_add_text(&out, entry.repair);
    return command_print(explaining->command, &out);
}

static bool explain_set(struct explaining *explaining, const char *before, const struct text_set *rules)
{
    for (size_t i = 0; i < rules->count; i++) {
        if (!explain(explaining, before, rules->items[i])) {
            return false;
        }
    }
    return true;
}

static bool explain_result(struct explaining *explaining)
{
    struct command *command = explaining->command;
    struct result_rules rules;
    if (!result_rules_read(judge_access(&command->context), command_option(command, RESULT), &rules)) {
        return false;
    }
    if (rules.errors.count + rules.notes.count == 0) {
        struct buffer out;
        command_message(command, &out);
        buffer_add_string(&out, "no findings");
        return command_print(command, &out);
    }
    return explain_set(explaining, "error ", &rules.errors) && explain_set(explaining, "info ", &rules.notes);
}

static bool explain_named(struct explaining *explaining)
{
    const struct options *given = &explaining->command->options;
    for (size_t i = 0; i < given->count; i++) {
        if (!explain(explaining, "", native_text_decode(given->arena, given->uses[i].values[0]))) {
            return false;
        }
    }
    return true;
}

static bool refuse_unknown(struct explaining *explaining)
{
    struct buffer message;
    command_message(explaining->command, &message);
    buffer_add_string(&message, "no such rule: ");
    buffer_add_text(&message, buffer_text(&explaining->unknown));
    return command_refuse(explaining->command, &message);
}

static bool check_choice(struct command *command, bool has_result)
{
    struct buffer message;
    if (has_result != options_has(&command->options, RULE)) {
        return true;
    }
    command_message(command, &message);
    buffer_add_string(&message, "explain takes either rules or --result");
    return command_refuse(command, &message);
}

static bool run(struct command *command, int *exit_code)
{
    struct explaining explaining = {.command = command};
    bool has_result = options_has(&command->options, RESULT);
    buffer_start(&explaining.unknown, command_arena(command));
    if (!check_choice(command, has_result) || !rule_texts_load(judge_access(&command->context), &explaining.rules) ||
        !(has_result ? explain_result(&explaining) : explain_named(&explaining))) {
        return false;
    }
    *exit_code = EXIT_PASS;
    return explaining.unknown.length == 0 || refuse_unknown(&explaining);
}

const struct command_entry explain_command = {"explain", NULL, &parser, NULL, run};
