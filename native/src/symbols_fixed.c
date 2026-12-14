#include "symbols_fixed.h"

static const char test_kind[] = "c_test";
static const char *const interface_prefixes[] = {"__asan_", "__lsan_", "__msan_", "__tsan_", "__ubsan_", "__sanitizer_"};
static const char *const exec_family[] = {
    "execl", "execle", "execlp", "execv", "execve", "execvp", "execvpe", "fexecve", "posix_spawn", "posix_spawnp", "system", "popen",
};

static bool sanitizer_interface(struct text symbol)
{
    bool found = false;
    for (size_t index = 0; index < sizeof interface_prefixes / sizeof interface_prefixes[0]; index++) {
        found = found || text_starts_with(symbol, text_of(interface_prefixes[index]));
    }
    return found;
}

static bool exec_call(struct text symbol)
{
    bool found = false;
    for (size_t index = 0; index < sizeof exec_family / sizeof exec_family[0]; index++) {
        found = found || text_is(symbol, exec_family[index]);
    }
    return found;
}

static bool test_code(const struct symbols_target *target)
{
    const struct kind_entry *entry = symbols_kinds_find(target->kinds, target->facts->label);
    return text_is(target->facts->kind, test_kind) || (entry != NULL && entry->fixture);
}

bool symbols_fixed_refused(const struct symbols_target *target, struct text symbol)
{
    return sanitizer_interface(symbol) || (exec_call(symbol) && test_code(target));
}
