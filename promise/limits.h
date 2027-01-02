/* Limits and target defaults of the bounded promise prover (`gate//promise:run`).
 * Every time, memory and size bound lives here in one place. */
#ifndef PROMISE_LIMITS_H
#define PROMISE_LIMITS_H

#define PROMISE_ARCH "x86_64"
/* Processor time of one run of the prover. */
#define PROMISE_TIME_LIMIT_S 120U
/* Elapsed time after which a run of the prover hangs. It is a fault, never an answer, so it is far above what a busy machine needs. */
#define PROMISE_HANG_LIMIT_S 3600U
#define PROMISE_MEMORY_LIMIT_BYTES 2147483648UL
#define PROMISE_INPUT_LIMIT_BYTES 67108864UL
#define PROMISE_SOURCE_MAX 64U
#define PROMISE_UNITS_MAX 129U
#define PROMISE_OUTPUT_LIMIT_BYTES 67108864UL
#define PROMISE_CALLERS_OUTPUT_LIMIT_BYTES 268435456UL
#define PROMISE_STDERR_LIMIT_BYTES 4096UL
#define PROMISE_JSON_MAX_NODES 8388608U
#define PROMISE_JSON_MAX_DEPTH 512U
#define PROMISE_SYMBOL_NAME_MAX 4096U
#define PROMISE_MAX_PROMISES 128U
#define PROMISE_NAME_MAX 128U
#define PROMISE_PROP_MAX 256U
#define PROMISE_MAX_FIELDS 64U
#define PROMISE_VALUE_MAX 256U
#define PROMISE_RENAME_IDENTS_MAX 4096U
#define PROMISE_RENAME_HEADERS_MAX 256U
#define PROMISE_COMBINED_LIMIT_BYTES 67108864UL
#define PROMISE_STATIC_VARS_MAX 256U
#define PROMISE_PATH_MAX 1024U
#define PROMISE_REASON_MAX 256U

#endif
