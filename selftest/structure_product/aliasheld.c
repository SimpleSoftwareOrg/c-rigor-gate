#include <stdint.h>
/* turn() reaches itself through a record read as another type. The typedef slot is the second name after its record, beside a struct slot of data. */
typedef int step_fn(int);
typedef long wide_fn(long);
struct slot {
    int32_t shown;
};
typedef struct { step_fn *run; } *slot_place, slot;
struct view {
    wide_fn *run;
};
int32_t turn(int32_t depth);
static const slot table[1][2] = {{{turn}}};

static long call(const struct view *seen, long depth)
{
    return seen->run(depth);
}

int32_t turn(int32_t depth)
{
    const void *memory = table;
    return depth > 0 && call(memory, depth - 1) > 0 ? 1 : 0;
}
