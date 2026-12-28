/* Promises in plain C, run as ctest property tests (docs/promise.md).
 *
 * For a function `f`, the promise file defines:
 *
 *     struct f_given { ... };
 *     struct f_got { ... };
 *     static bool f_requires(const struct f_given *given);
 *     static bool f_ensures(const struct f_given *given, const struct f_got *got);
 *     static void f_run(const struct f_given *given, struct f_got *got);
 *     static void f_draw(ctest_draw_t *draw, struct f_given *given);
 *     PROMISE(f)
 *
 * `requires` and `ensures` are pure; `run` only calls the function; `draw` stays apart from them so a later prover can call
 * `requires`, `run` and `ensures` without it. PROMISE(f) defines `static void t_f(ctest_t *t)` for CTEST_SUITE.
 */
#ifndef CTEST_PROMISE_H
#define CTEST_PROMISE_H

#include "property.h"

#include <stdbool.h>
#include <string.h>

#ifdef CTEST_PROMISE_PROVE

#undef CTEST_SUITE
#define CTEST_SUITE(suite_name, ...) _Static_assert(1, "ctest_suite");

#define PROMISE(f) extern const char ctest_promise_marker_##f[1];

#else

#define PROMISE(f)                                                              \
    static void f##_promise_body(ctest_t *t, ctest_draw_t *draw) {              \
        struct f##_given given;                                                 \
        struct f##_got got;                                                     \
        memset(&given, 0, sizeof given);                                        \
        memset(&got, 0, sizeof got);                                            \
        f##_draw(draw, &given);                                                 \
        if (!f##_requires(&given)) {                                            \
            ctest_reject(draw);                                                 \
            return;                                                             \
        }                                                                       \
        f##_run(&given, &got);                                                  \
        CHECK(t, f##_ensures(&given, &got));                                    \
    }                                                                           \
    static void t_##f(ctest_t *t) {                                             \
        ctest_property_promise(t, f##_promise_body, __FILE__, __LINE__);        \
    }

#endif

#endif
