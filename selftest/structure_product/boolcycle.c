#include "boolcycle.h"
/* The first half of a cycle through a pointer from one source to another (boolcycle_step.c). clang has nothing to warn of here
   and writes the type of the pointer with _Bool. */
bool run_check(check_fn check, int32_t value)
{
    return check(value == 0, value);
}
