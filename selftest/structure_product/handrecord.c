#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
/* The call hands over a callback of another type and, by address and as a pointer to void, a record that holds read_step(). */
typedef bool keep_fn(const void *rows, int32_t row);
typedef int32_t step_fn(int32_t step);
struct steps { size_t count; step_fn *read; };
extern const struct steps handrecord_steps;
int32_t rows_with(keep_fn *keep, const void *context);

static bool keep_row(const void *rows, int32_t row)
{
    return rows != NULL && row > 0;
}

static int32_t read_step(int32_t step)
{
    return step > 0 ? rows_with(keep_row, &handrecord_steps) : 0;
}

const struct steps handrecord_steps = {1, read_step};
