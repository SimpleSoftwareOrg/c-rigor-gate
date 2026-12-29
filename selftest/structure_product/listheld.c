#include <stdint.h>
/* turn() reaches itself through a record read as another type. A macro writes both unnamed members of a record, so clang names one place for both. */
#define SLOT_MEMBERS _Alignas(int64_t) struct { int64_t shown; }; _Alignas(int64_t) struct { step_fn *run; };
#define VIEW_MEMBERS _Alignas(int64_t) struct { int64_t shown; }; _Alignas(int64_t) struct { wide_fn *run; };
typedef int step_fn(int);
typedef long wide_fn(long);
struct slot {
    SLOT_MEMBERS
};
struct view {
    VIEW_MEMBERS
};
struct port {
    wide_fn *run;
};
int32_t turn(int32_t depth);
static const struct slot table[1][2] = {{{.run = turn}}};

static long start(const struct port *port, long depth)
{
    return port->run(depth);
}

static long call(const struct view *seen, long depth)
{
    const struct port port = {.run = seen->run};
    return start(&port, depth);
}

int32_t turn(int32_t depth)
{
    const void *memory = table;
    return depth > 0 && call(memory, depth - 1) > 0 ? 1 : 0;
}
