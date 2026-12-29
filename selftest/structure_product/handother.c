#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
/* row_count() hands keep_row() to a function without a body. read_step() reaches it and is of another type, so nothing calls it from there. */
typedef int32_t step_fn(int32_t step);
struct steps { step_fn *read; };
extern const struct steps handother_steps;
int32_t rows_each(bool (*keep)(const void *rows, int32_t row), const void *rows);

static bool keep_row(const void *rows, int32_t row)
{
    return rows != NULL && row > 0;
}

static int32_t row_count(const int32_t *rows)
{
    return rows_each(keep_row, rows);
}

static int32_t read_step(int32_t step)
{
    return row_count(&step);
}

const struct steps handother_steps = {read_step};
