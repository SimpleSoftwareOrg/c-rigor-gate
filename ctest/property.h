/* ctest property tests (docs/ctest.md "Property tests"): a body that draws its input from the harness and runs for a
 * fixed number of cases. The harness shrinks a failing case and prints a token that repeats it.
 *
 *     static void pages_body(ctest_t *t, ctest_draw_t *draw) {
 *         uint64_t rows = ctest_draw_below(draw, 1000);
 *         CHECK(t, pages_for(rows) * 50 >= rows);
 *     }
 *     static void t_pages(ctest_t *t) { CHECK_PROPERTY(t, pages_body); }
 */
#ifndef CTEST_PROPERTY_H
#define CTEST_PROPERTY_H

#include "ctest.h"

#include <stddef.h>
#include <stdint.h>

/* The most numbers one case may draw; a case that draws more fails. */
enum { CTEST_DRAWS_MAX = 1024 };

typedef struct ctest_draw ctest_draw_t;
typedef void (*ctest_property_fn)(ctest_t *t, ctest_draw_t *draw);

/* A number in 0..bound-1. One draw; shrinks toward 0. A bound of 0 fails the case. */
uint64_t ctest_draw_below(ctest_draw_t *draw, uint64_t bound);

/* A number in low..high, both included. One draw; shrinks toward the number of the range that is nearest to 0. low > high fails
 * the case. */
int64_t ctest_draw_between(ctest_draw_t *draw, int64_t low, int64_t high);

/* Writes 0..capacity bytes to buffer and returns how many. One draw per byte, and one more when the buffer is not full;
 * shrinks toward no bytes, then toward zero bytes. A capacity the case has no draws left for (CTEST_DRAWS_MAX) fails it. */
size_t ctest_draw_bytes(ctest_draw_t *draw, unsigned char *buffer, size_t capacity);

/* Says that this case is no valid input; the body returns after it. Its passed checks do not count, a failed one still does.
 * A property whose cases are all rejected fails. */
void ctest_reject(ctest_draw_t *draw);

void ctest_property(ctest_t *t, ctest_property_fn body, const char *file, int line);

/* Runs body for the fixed number of cases like ctest_property, and fails saying the promise was not tested when fewer than a
 * quarter of the cases are accepted (outside --replay). At most one property in a test. */
void ctest_property_promise(ctest_t *t, ctest_property_fn body, const char *file, int line);

/* Runs body for the fixed number of cases. At most one in a test. */
#define CHECK_PROPERTY(t, body) ctest_property((t), (body), __FILE__, __LINE__)

#endif
