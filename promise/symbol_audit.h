#ifndef PROMISE_SYMBOL_AUDIT_H
#define PROMISE_SYMBOL_AUDIT_H

#include "cbmc.h"

#include <stdbool.h>
#include <stddef.h>

bool promise_audit_symbols(const promise_opts_t *opts, const char **error, char *err_out, size_t err_cap);

#endif
