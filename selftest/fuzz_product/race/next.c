#define _GNU_SOURCE
#include <dlfcn.h>

#include "selftest/scratch_fuzz/race/next.h"

void *next_named(const char *name) {
    return dlsym(RTLD_NEXT, name);
}
