#include <stdint.h>
/* The limit: a record alone that holds a function pointer is no callback, although steps_run() can call read_step(). */
typedef int32_t step_fn(int32_t step);
struct steps { step_fn *read; };
extern const struct steps handalone_steps;
int32_t steps_run(const struct steps *steps);

static int32_t read_step(int32_t step)
{
    return step > 0 ? steps_run(&handalone_steps) : 0;
}

const struct steps handalone_steps = {read_step};
