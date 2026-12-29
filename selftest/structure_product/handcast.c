#include <stdbool.h>
#include <stdint.h>
/* The cycle of a cast pointer: rows_each() is given read_step() under the type of another function, which the types of its call do not say. */
typedef bool (*keep_row)(const void *rows, int32_t row);
typedef int32_t step_fn(int32_t step);
struct steps { step_fn *read; };
extern const struct steps handcast_steps;
int32_t rows_each(keep_row keep, const void *rows);

static keep_row as_row(step_fn *step)
{
    return (keep_row)(uintptr_t)step;
}

static int32_t read_step(int32_t step)
{
    return rows_each(as_row(handcast_steps.read), &step);
}

const struct steps handcast_steps = {read_step};
