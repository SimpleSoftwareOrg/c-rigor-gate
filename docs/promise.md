# Promises in plain C: `c_promise` and `PROMISE`

A promise states what a function needs (`requires`) and what it guarantees (`ensures`), written in plain C and run as a
`ctest` property test ([ctest.md](ctest.md)). Promises live in a package named `promises` directly below the module's
package, in C files of their own, never inside the module itself.

## The rule
```starlark
c_promise(
    name = "conv_promises",
    srcs = ["conv_promises.c"],
    deps = ["gate//rt:conv"],
)
```

`c_promise` is a thin layer over `c_test`. It takes `name`, `srcs` and `deps`, links `gate//ctest:ctest`, and produces the
same test, results, coverage, facts and structure targets as `c_test`. Both the macro in `rules/c.bzl` and `rigor buckfiles`
refuse a `c_promise` outside a package named `promises` (either `promises` or `.../promises`); `rigor buckfiles` reports
`promise-location`.

In the gate's C judges, `c_promise` counts as a test kind alongside `c_test` and `c_model` (`facts_kind_is_test` in
`native/src/facts.c`, and the lists in `native/src/buckfiles_rules.c`, `native/src/decoupling_uses.c`,
`native/src/semantic_table.c`, `native/src/symbols_kinds.c`, and `native/src/symbols_threads.c`).

## The shape
For a function `f`, include `"ctest/promise.h"` and define:

```c
struct f_given { /* arguments, and the values its pointers point at before the call */ };
struct f_got   { /* the result, and the values its pointers point at after the call */ };

static bool f_requires(const struct f_given *given);
static bool f_ensures(const struct f_given *given, const struct f_got *got);
static void f_run(const struct f_given *given, struct f_got *got);
static void f_draw(ctest_draw_t *draw, struct f_given *given);

PROMISE(f)
```

- `f_requires` and `f_ensures` are pure.
- `f_run` only calls the function.
- `f_draw` stays separate from `f_requires`, `f_run` and `f_ensures` so a later prover can call those three without it.
- `PROMISE(f)` defines `static void t_f(ctest_t *t)` (register `{ "f", t_f }` in `CTEST_SUITE`). It has no trailing semicolon.

For each of the 100 cases of the property, `PROMISE(f)` zeroes `given` and `got`, calls `f_draw(draw, &given)`, rejects the
case with `ctest_reject(draw)` when `f_requires(&given)` is false, otherwise calls `f_run(&given, &got)` and checks
`f_ensures(&given, &got)`.

A failing check is shrunk and prints the replay token exactly as every `ctest` property test does. When fewer than a
quarter of the 100 drawn cases meet `f_requires` (outside `--replay`), `ctest_property_promise` fails the test with
`the promise was not tested: only N of 100 cases met requires`.

## Example
For `conv_u64_to_u8` from `rt/conv.h`, which returns `CONV_OK` and writes `*out` when the value fits, or returns
`CONV_RANGE` and leaves `*out` unchanged:

```c
#include "ctest/promise.h"
#include "rt/conv.h"

struct conv_u64_to_u8_given {
    uint64_t value;
    uint8_t before;
};

struct conv_u64_to_u8_got {
    enum conv_status status;
    uint8_t after;
};

static bool conv_u64_to_u8_requires(const struct conv_u64_to_u8_given *given) {
    (void)given;
    return true;
}

static bool conv_u64_to_u8_ensures(const struct conv_u64_to_u8_given *given,
                                   const struct conv_u64_to_u8_got *got) {
    if (given->value <= UINT8_MAX) {
        return got->status == CONV_OK && (uint64_t)got->after == given->value;
    }
    return got->status == CONV_RANGE && got->after == given->before;
}

static void conv_u64_to_u8_run(const struct conv_u64_to_u8_given *given,
                               struct conv_u64_to_u8_got *got) {
    uint8_t out = given->before;
    got->status = conv_u64_to_u8(given->value, &out);
    got->after = out;
}

static void conv_u64_to_u8_draw(ctest_draw_t *draw, struct conv_u64_to_u8_given *given) {
    uint64_t bucket = ctest_draw_below(draw, 4U);
    if (bucket == 0U) {
        given->value = ctest_draw_below(draw, (uint64_t)UINT8_MAX + 1U);
    } else if (bucket == 1U) {
        given->value = (uint64_t)(UINT8_MAX - 8U) + ctest_draw_below(draw, 17U);
    } else if (bucket == 2U) {
        given->value = (uint64_t)UINT8_MAX + 1U + ctest_draw_below(draw, 10000U);
    } else {
        given->value = ctest_draw_below(draw, UINT64_MAX);
    }
    given->before = 0U;
    (void)conv_u64_to_u8(ctest_draw_below(draw, (uint64_t)UINT8_MAX + 1U), &given->before);
}

PROMISE(conv_u64_to_u8)

CTEST_SUITE("conv_promises", { "conv_u64_to_u8", t_conv_u64_to_u8 })
```

See `selftest/promise/promises/`, `selftest/promise/utf8/` and `selftest/promise.sh` for the full selftest suite.

## Comparing with a reference
Use a reference when a fast implementation (working on several bytes at a time, skipping branches, or using a lookup table)
must agree with a short, slow implementation that is written to be read.

- Keep the reference as a `static` function in a file of the `promises` package, defined beside the promise in the `.c` file
  (or included there). `c_promise` takes only `name`, `srcs` and `deps` (no `headers` attribute), so defining the `static`
  reference in the promise's `.c` file needs nothing new in `ctest/promise.h` or `rules/c.bzl`.
- In `f_ensures`, compute the reference result from `given` and compare it with `got`. Keep the reference independent of the
  fast code: no shared helpers, tables or bit masks.
- Draw lengths, boundary bytes and alignment offsets that reach the fast path, the tail (last block) and unaligned addresses.
  `selftest/promise/utf8/` holds an 8-byte-at-a-time UTF-8 start-byte counter (`utf8_count_fast`) and a planted last-block
  fault (`utf8_count_fast_buggy`), checked against a byte-by-byte `static` reference in
  `selftest/promise/promises/utf8_promises.c` and `selftest/promise/promises/red_utf8_last_block.c`.
- No product target can link a `c_promise` target: `c_promise` takes no `visibility` attribute and wraps `c_test`
  (`native.cxx_test` with `visibility = grade_visibility()`, private outside a grade), and `rigor buckfiles` lists
  `c_promise` among test targets (`native/src/buckfiles_rules.c`, `native/src/buckfiles_targets.c`), refusing any `deps`,
  `exported_deps` or `runtime` reference to one with `bad-argument` (`why: "test-target"`).
- A reference that shares a mistake with the fast version shows nothing about that mistake. Comparing two functions only
  catches places where they disagree.

## What it does not show
- Inputs that `f_draw` never produces. Only 100 cases run per test; a bug in an unreached corner is not seen.
- That `f_requires` or `f_ensures` is complete or faithful to the specification. A trivial `f_ensures` returning `true` passes.
- Formal proof. Passing a property test is sampling, not a proof for all inputs.
- Purity of `f_requires` and `f_ensures`, or that `f_run` only calls `f`. Those are conventions for a later prover.
