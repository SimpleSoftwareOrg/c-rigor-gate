#ifndef RIGOR_PROMISE_PATH_H
#define RIGOR_PROMISE_PATH_H

#include "text.h"

bool promise_path(struct text path, struct text *prefix);
bool promise_package_removed(struct text prefix, const struct text *paths, size_t count);

#endif
