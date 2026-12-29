#include <stdint.h>
/* turn() reaches itself through a union read as another type, without an array. A macro writes both unnamed members of each union. */
#define SLOT_MEMBERS _Alignas(int64_t) struct { int64_t shown; }; _Alignas(int64_t) struct { step_fn *run; };
#define VIEW_MEMBERS _Alignas(int64_t) struct { int64_t shown; }; _Alignas(int64_t) struct { wide_fn *run; };
typedef int step_fn(int);
typedef long wide_fn(long);
enum kind { KIND_SHOWN, KIND_RUN };
struct slot {
    enum kind kind;
    union slot_held {
        SLOT_MEMBERS
    } held;
};
struct view {
    enum kind kind;
    union view_held {
        VIEW_MEMBERS
    } held;
};
struct port {
    wide_fn *run;
};
int32_t turn(int32_t depth);
static const struct slot table = {.kind = KIND_RUN, .held = {.run = turn}};

static long start(const struct port *port, long depth)
{
    return port->run(depth);
}

static long call(const struct slot *slot, long depth)
{
    const struct view seen = {.kind = slot->kind, .held = {.shown = slot->held.shown}};
    const struct port port = {.run = seen.held.run};
    return start(&port, depth);
}

int32_t turn(int32_t depth)
{
    return depth > 0 && call(&table, depth - 1) > 0 ? 1 : 0;
}
