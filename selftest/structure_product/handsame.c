#include <stdint.h>
/* The cycle: read_step() hands a pointer of its own type to a function without a body, which may be read_step(). */
typedef int32_t step_fn(int32_t step);
struct steps { step_fn *read; };
extern const struct steps handsame_steps;
int32_t steps_each(step_fn *next, int32_t step);

static int32_t plain_step(int32_t step)
{
    return step;
}

static int32_t read_step(int32_t step)
{
    return steps_each(plain_step, step);
}

const struct steps handsame_steps = {read_step};
