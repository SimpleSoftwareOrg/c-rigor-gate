#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
/* rows_say() names no parameter for keep_row(), so what it calls cannot be told and may be read_step(). */
typedef int32_t step_fn(int32_t step);
struct steps { step_fn *read; };
extern const struct steps handuntold_steps;
int32_t rows_say(const char *format, ...);

static bool keep_row(const void *rows, int32_t row)
{
    return rows != NULL && row > 0;
}

static int32_t read_step(int32_t step)
{
    return rows_say("keep", keep_row, step);
}

const struct steps handuntold_steps = {read_step};
