#include "ctest/ctest.h"

#include <string.h>

typedef struct {
    char letter;
    long number;
} gap_t;

static volatile size_t whole = sizeof(gap_t); /* read at run time, so that the compiler copies and compares every byte */

/* Nobody writes the bytes between `letter` and `number`. */
static void t_whole_record(ctest_t *t) {
    static gap_t copy;
    gap_t record;
    record.letter = 'a';
    record.number = 1;
    memcpy(&copy, &record, whole);
    ctest_raw(&copy, sizeof copy);
    ctest_raw(&record, sizeof record);
    CHECK_EQ_I64(t, memcmp(&copy, &record, whole), 0);
}

CTEST_SUITE("gap", { "whole_record", t_whole_record })
