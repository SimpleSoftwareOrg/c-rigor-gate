#include "boolcycle.h"
/* The second half: check_step() is called through the pointer of run_check() (boolcycle.c), and calls run_check(). The switch
   raises a warning that is off (-Wswitch-enum), and from then on clang writes bool for _Bool in the types of this source. */
static int32_t rest_of(enum pace pace, int32_t value)
{
    switch (pace) {
    case PACE_MORE:
        return value - 1;
    default:
        return 0;
    }
}

static bool check_step(bool last, int32_t value)
{
    return last || run_check(check_step, rest_of(value > 1 ? PACE_MORE : PACE_LAST, value));
}

bool start_check(int32_t value)
{
    return check_step(false, value);
}
