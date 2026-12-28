/* Alpha-renames preprocessed C17 promise files so OLD and NEW coexist in one CBMC program without collisions. */
#ifndef PROMISE_RENAME_H
#define PROMISE_RENAME_H

#include "limits.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    char items[PROMISE_RENAME_HEADERS_MAX][PROMISE_PATH_MAX];
    uint32_t count;
    char verified[PROMISE_RENAME_HEADERS_MAX][PROMISE_PATH_MAX];
    uint32_t verified_count;
    bool has_memcpy_decl;
} promise_sys_state_t;

typedef struct {
    char *buf;
    size_t cap;
    size_t len;
    bool overflow;
} promise_outbuf_t;

void promise_sys_state_init(promise_sys_state_t *state);

bool promise_sys_is_verified(const promise_sys_state_t *sys, const char *path);

/* Records paths entered with line-marker flag 3 whose spans are byte-for-byte identical in both files. */
bool promise_sys_compute_shared(const char *old_src, size_t old_len, const char *new_src, size_t new_len,
                                promise_sys_state_t *sys, const char **error);

/* Collects user-declared tags and ordinary identifiers from non-system sections of `src`,
 * then emits `src` into `out` with those identifiers prefixed by `prefix`.
 * Only verified-identical system headers already recorded in `sys` (when `skip_seen_sys` is true) are omitted. */
bool promise_rename_emit(const char *src, size_t src_len, const char *prefix, bool skip_seen_sys,
                         promise_sys_state_t *sys, promise_outbuf_t *out, const char **error);

bool promise_outbuf_append(promise_outbuf_t *out, const char *data, size_t len);
bool promise_outbuf_puts(promise_outbuf_t *out, const char *str);
bool promise_outbuf_printf(promise_outbuf_t *out, const char *fmt, ...);

#endif
