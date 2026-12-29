#include <stdint.h>
/* find_step() gives a function pointer to its caller: steps_find() can call what it gets, which is read_step(). */
typedef int32_t step_fn(int32_t step);
struct steps { step_fn *read; };
extern const struct steps handgives_steps;
int32_t steps_find(void (*find)(step_fn **found), int32_t step);

static void find_step(step_fn **found)
{
    *found = handgives_steps.read;
}

static int32_t read_step(int32_t step)
{
    return steps_find(find_step, step);
}

const struct steps handgives_steps = {read_step};
