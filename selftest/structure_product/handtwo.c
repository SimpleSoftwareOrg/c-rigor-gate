#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
/* Two callbacks in one call: the second is of the type of read_step(), the first is not. */
typedef bool keep_fn(const void *rows, int32_t row);
typedef int32_t step_fn(int32_t step);
struct steps { step_fn *read; };
extern const struct steps handtwo_steps;
int32_t rows_step(keep_fn *keep, step_fn *next, const void *rows);

static bool keep_row(const void *rows, int32_t row)
{
    return rows != NULL && row > 0;
}

static int32_t plain_step(int32_t step)
{
    return step;
}

static int32_t read_step(int32_t step)
{
    return rows_step(keep_row, plain_step, &step);
}

const struct steps handtwo_steps = {read_step};
