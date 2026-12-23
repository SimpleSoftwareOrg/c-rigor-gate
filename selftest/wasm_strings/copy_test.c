#include "ctest/ctest.h"
#include "own_string.h"

#include <stdbool.h>
#include <stdint.h>

/* The copy functions of toolchains/wasm/rt/fsl.c, which selftest/toolchain.sh gives other names, so that the test can run them natively
   beside libc's. Each call works in the middle of a filled buffer, and every byte of the buffer is compared afterwards. */

enum { LENGTHS = 81, OFFSETS = 9, MARGIN = 24, ROOM = 2 * MARGIN + LENGTHS + 2 * OFFSETS, STEP = 37, FILL = 0xA5 };

static unsigned char work[ROOM];
static unsigned char before[ROOM];

static unsigned char pattern(size_t at) {
    return (unsigned char)(at * STEP + 1);
}

static void prepare(void) {
    for (size_t i = 0; i < ROOM; i++) {
        work[i] = pattern(i);
        before[i] = pattern(i);
    }
}

/* Whether work holds, at TO, the N bytes that were at FROM, and otherwise what it held. */
static bool moved(size_t to, size_t from, size_t n) {
    bool right = true;
    for (size_t i = 0; i < ROOM; i++) {
        bool inside = i >= to && i - to < n;
        right = right && work[i] == before[inside ? i - to + from : i];
    }
    return right;
}

static void t_copies(ctest_t *t) {
    static unsigned char source[ROOM];
    for (size_t n = 0; n < LENGTHS; n++) {
        for (size_t place = 0; place < (size_t)OFFSETS * OFFSETS; place++) {
            size_t to = MARGIN + place / OFFSETS;
            size_t from = MARGIN + place % OFFSETS;
            prepare();
            for (size_t i = 0; i < ROOM; i++) {
                source[i] = (unsigned char)~pattern(i);
            }
            bool same = own_memcpy(work + to, source + from, n) == work + to;
            for (size_t i = 0; i < ROOM; i++) {
                bool inside = i >= to && i - to < n;
                same = same && work[i] == (inside ? source[i - to + from] : before[i]);
            }
            CHECK(t, same);
        }
    }
}

static void t_moves(ctest_t *t) {
    for (size_t n = 0; n < LENGTHS; n++) {
        for (size_t place = 0; place < (size_t)OFFSETS * 2 * OFFSETS; place++) {
            size_t from = MARGIN + OFFSETS + place / (2 * OFFSETS);
            size_t to = from + place % (2 * OFFSETS) - OFFSETS;
            prepare();
            CHECK(t, own_memmove(work + to, work + from, n) == work + to);
            CHECK(t, moved(to, from, n));
        }
    }
}

static void t_sets(ctest_t *t) {
    for (size_t n = 0; n < LENGTHS; n++) {
        for (size_t to = MARGIN; to < MARGIN + OFFSETS; to++) {
            prepare();
            bool same = own_memset(work + to, FILL - 0x100, n) == work + to;
            for (size_t i = 0; i < ROOM; i++) {
                same = same && work[i] == (i >= to && i - to < n ? FILL : before[i]);
            }
            CHECK(t, same);
        }
    }
}

CTEST_SUITE("wasm_copies", { "copies", t_copies }, { "moves", t_moves }, { "sets", t_sets })
