#include <stdint.h>
/* turn() reaches itself through a record read as another type. The unnamed record inside sizeof belongs to no member: held is the next one. */
typedef int step_fn(int);
typedef long wide_fn(long);
struct slot {
    char room[sizeof(struct { int64_t first; })];
    struct { step_fn *run; } held;
};
struct view {
    char room[sizeof(int64_t)];
    wide_fn *run;
};
int32_t turn(int32_t depth);
static const struct slot table[1][2] = {{{.held = {turn}}}};

static long call(const struct view *seen, long depth)
{
    return seen->run(depth);
}

int32_t turn(int32_t depth)
{
    const void *memory = table;
    return depth > 0 && call(memory, depth - 1) > 0 ? 1 : 0;
}
