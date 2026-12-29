#include <stdint.h>
#include <string.h>
/* The two types of ports.c beside a cleared grid of function pointers: its conversion unties the types, and a cycle is possible. */
typedef int (*read_fn)(int);
typedef long (*write_fn)(long, long);
struct grid_ops {
    read_fn read;
};
static read_fn grid[3][4];

int32_t grid_read(const struct grid_ops *ops, int32_t v)
{
    return ops->read(v);
}

int64_t grid_write(write_fn fn, int64_t a, int64_t b)
{
    return fn(a, b);
}

static long posix_write(long a, long b)
{
    return a + b;
}

static int lazy_read(int v)
{
    return memset(grid, 0, sizeof grid) != 0 && grid_write(posix_write, v, 1) > 0 ? 1 : 0;
}

const struct grid_ops grid_ops = { lazy_read };
