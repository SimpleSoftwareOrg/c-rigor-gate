#include "sim_settings.h"

#include "grade_policy.h"
#include "left_to_judge.h"
#include "planner.h"
#include "product_files.h"
#include "sim_judge.h"

#include <string.h>

static struct sim_run *read_run(const struct grading *grading, struct planner *planner)
{
    planner_open(grading, "sim", planner);
    struct sim_run *run = sim_start(&planner->context);
    if (run == NULL || !sim_load_salt(run, product_files_salt(grading)) ||
        !sim_load_policy(run, grading_beside_product(grading, "policy.toml"))) {
        return NULL;
    }
    run->tier = text_is(grading->options.tier, "merge") ? SIM_MERGE : SIM_NIGHTLY;
    return run;
}

static void add_setting(struct sim_settings *settings, const struct buffer *setting)
{
    settings->words[settings->count++] = text_of("-c");
    settings->words[settings->count++] = buffer_text(setting);
}

static void add_salt(struct arena *arena, struct sim_settings *settings, const struct sim_salt *salt)
{
    struct buffer setting;
    buffer_start(&setting, arena);
    buffer_add_string(&setting, "rigor.sim_salt=");
    for (size_t i = 0; i < salt->length; i++) {
        buffer_add_hex(&setting, salt->bytes[i], 2);
    }
    if (salt->length > 0) {
        add_setting(settings, &setting);
    }
}

static void add_soak(struct arena *arena, struct sim_settings *settings, const struct sim_run *run)
{
    long long days = sim_soak_required(run);
    struct buffer setting;
    if (days == 0) {
        return;
    }
    buffer_start(&setting, arena);
    buffer_add_string(&setting, "rigor.sim_soak_days=");
    buffer_add_signed(&setting, days);
    add_setting(settings, &setting);
    settings->soak = json_string(arena, run->policy.target);
}

static void add_house_rules(const struct grading *grading, struct planner *planner, struct sim_settings *settings)
{
    struct json_value *document = NULL;
    planner_open(grading, "structure", planner);
    if (!grade_policy_load(&planner->context, grading_beside_product(grading, "policy.toml"), &document)) {
        return;
    }
    const struct json_value *global = json_get_literal(document, "global");
    const struct json_value *rules = global != NULL && global->kind == JSON_OBJECT ? json_get_literal(global, "house_rules") : NULL;
    if (rules != NULL && rules->kind == JSON_ARRAY && rules->count > 0) {
        settings->words[settings->count++] = text_of("-c");
        settings->words[settings->count++] = text_of("rigor.house_rules=yes");
    }
}

void sim_settings_read(const struct grading *grading, struct sim_settings *settings)
{
    struct planner planner;
    const struct sim_run *run = read_run(grading, &planner);
    memset(settings, 0, sizeof *settings);
    settings->soak = json_new(grading->arena, JSON_NULL);
    if (run != NULL) {
        add_salt(grading->arena, settings, &run->salt);
        add_soak(grading->arena, settings, run);
        settings->needs_facts = run->policy.required;
        settings->needs_table = run->policy.profiles.count > 0;
    } else if (!grading->is_test_author) {
        left_to_judge_note(grading, "sim", &planner.problem);
    }
    add_house_rules(grading, &planner, settings);
}
