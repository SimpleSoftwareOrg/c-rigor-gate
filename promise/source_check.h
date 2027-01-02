#ifndef PROMISE_SOURCE_CHECK_H
#define PROMISE_SOURCE_CHECK_H

#include "source_binding.h"
#include "sources.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef bool (*promise_source_guard_site_fn)(void *ctx, uint32_t source_index, size_t offset);

bool promise_sources_check(const char *promise_text, size_t promise_length, const char **error);

/* Gives every construct that the prover and the compiler may read differently to `visit`. */
bool promise_sources_check_module(const binding_names_t *names, promise_source_guard_site_fn visit, void *ctx, const char **error);

#endif
