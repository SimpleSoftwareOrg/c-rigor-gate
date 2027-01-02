#ifndef PROMISE_SOURCES_H
#define PROMISE_SOURCES_H

#include "limits.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    const char *file_path;
    const char *shown_path;
    char digest[65];
} promise_source_t;

typedef struct {
    promise_source_t items[PROMISE_SOURCE_MAX];
    uint32_t count;
} promise_source_list_t;

promise_source_list_t *promise_sources_active(void);

bool promise_source_register(promise_source_list_t *list, const char *file_path, const char **error);

bool promise_source_name(promise_source_list_t *list, const char *shown_path, const char **error);

bool promise_sources_finish_names(promise_source_list_t *list, const char **error);

bool promise_source_path_valid(const char *path, const char **error);

void promise_run_set_proof(void);

bool promise_run_is_proof(void);

/* A file of the runner itself that the prover reads after the sources, or NULL. */
void promise_model_set(const char *path);

/* NULL when the texts use no function of the runner. */
const char *promise_model_path(void);

int promise_inputs_append(char **argv, int argc, const char *primary);

#endif
