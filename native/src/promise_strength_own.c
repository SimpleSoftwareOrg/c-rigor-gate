#include "promise_strength_internal.h"

static size_t duplicate_index(const struct strength_module *module, size_t index)
{
    size_t limit = module->report->mutant_count;
    while (limit > 0 && module->run.verdicts[index].kind == VERDICT_DUPLICATE) {
        const struct mutant *original = module->run.verdicts[index].original;
        if (original == NULL) {
            return (size_t)-1;
        }
        size_t next = (size_t)(original - module->report->mutants);
        if (next >= module->report->mutant_count) {
            return (size_t)-1;
        }
        index = next;
        limit--;
    }
    return index;
}

static bool own_live_verdict(struct strength_module *module, const struct strength_case *entry,
                             size_t index, struct strength_verdict *verdict)
{
    const struct mutant *mutant = &module->report->mutants[index];
    struct test_target target = {entry->test_key, entry->test_id};
    const struct json_value *record = json_get(mutant->runs, entry->test_key);
    struct test_answer answer;
    if (!outcome_of_test(&module->run, record, &target, &answer)) {
        return false;
    }
    if (answer.outcome == TEST_SKIPPED) {
        *verdict = (struct strength_verdict){false, true, VERDICT_UNRUN};
    } else if (answer.outcome == TEST_ASSERTED) {
        *verdict = (struct strength_verdict){true, false, VERDICT_KILLED_ASSERT};
    } else if (answer.outcome == TEST_CRASHED) {
        *verdict = (struct strength_verdict){true, false, VERDICT_KILLED_CRASH};
    } else if (answer.outcome == TEST_PASSED) {
        *verdict = (struct strength_verdict){false, false, VERDICT_SURVIVED};
    } else {
        *verdict = (struct strength_verdict){false, false, VERDICT_UNRUN};
    }
    return true;
}

static bool verdict_of_index(struct strength_module *module, const struct strength_case *entry,
                             size_t index, struct strength_verdict *verdict)
{
    enum verdict_kind kind = module->run.verdicts[index].kind;
    if (kind == VERDICT_UNVIABLE || kind == VERDICT_EQUIVALENT) {
        *verdict = (struct strength_verdict){false, false, kind};
        return true;
    }
    if (module->run.verdicts[index].missing_o0) {
        *verdict = (struct strength_verdict){false, false, VERDICT_UNRUN};
        return true;
    }
    return own_live_verdict(module, entry, index, verdict);
}

bool strength_own_verdict(struct strength_state *state, const struct strength_case *entry,
                          size_t index, struct strength_verdict *verdict)
{
    struct strength_module *module = &state->modules[entry->module_index];
    size_t resolved = duplicate_index(module, index);
    if (resolved == (size_t)-1) {
        *verdict = (struct strength_verdict){false, false, VERDICT_UNRUN};
        return true;
    }
    return verdict_of_index(module, entry, resolved, verdict);
}
