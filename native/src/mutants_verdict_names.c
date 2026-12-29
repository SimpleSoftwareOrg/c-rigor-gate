#include "mutants_verdict.h"

struct verdict_word {
    const char *name;
    bool killed;
    bool survivor;
};

static const struct verdict_word verdict_words[VERDICT_COUNT] = {
    {"killed-assert", true, false},
    {"killed-crash", true, false},
    {"killed-perf", true, false},
    {"survived", false, true},
    {"equivalent", false, false},
    {"duplicate", false, false},
    {"unviable", false, false},
    {"unrun", false, false},
};

const char *mutant_verdict_name(enum verdict_kind kind)
{
    return verdict_words[kind].name;
}

bool mutant_verdict_kills(enum verdict_kind kind)
{
    return verdict_words[kind].killed;
}

bool mutant_verdict_survives(enum verdict_kind kind)
{
    return verdict_words[kind].survivor;
}
