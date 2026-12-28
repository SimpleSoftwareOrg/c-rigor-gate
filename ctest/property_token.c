/* ctest property tests: the replay token. Lowercase hex without leading zeros, so each list of draws has one spelling. */
#include "property_internal.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

enum { SUM_DIGITS = 8, VALUE_DIGITS = 16 };
static const char g_version[] = "p1";
static ctest_draws_t g_read;

/* FNV-1a, 32 bits, over the name, its NUL and the token up to the '-'. One changed character always changes it. */
static uint32_t checksum(const char *name, const char *text, size_t length) {
    uint32_t sum = 2166136261U;
    for (size_t i = 0; i <= strlen(name); i++) {
        sum = (sum ^ (unsigned char)name[i]) * 16777619U;
    }
    for (size_t i = 0; i < length; i++) {
        sum = (sum ^ (unsigned char)text[i]) * 16777619U;
    }
    return sum;
}

int ctest_token_write(const char *name, const ctest_draws_t *draws, char *out, size_t cap) {
    size_t length = sizeof g_version - 1;
    int n;
    if (cap < sizeof g_version) {
        return -1;
    }
    memcpy(out, g_version, sizeof g_version);
    for (size_t i = 0; i < draws->count; i++) {
        n = snprintf(out + length, cap - length, ".%" PRIx64, draws->values[i]);
        if (n < 0 || (size_t)n >= cap - length) {
            return -1;
        }
        length += (size_t)n;
    }
    n = snprintf(out + length, cap - length, "-%08" PRIx32, checksum(name, out, length));
    return n < 0 || (size_t)n >= cap - length ? -1 : 0;
}

static int hex_digit(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

/* Reads one number at *text and moves past it; the digits must be the ones ctest_token_write prints. */
static int read_hex(const char **text, uint64_t *value) {
    const char *start = *text;
    size_t digits = 0;
    *value = 0;
    while (hex_digit(start[digits]) >= 0) {
        if (digits == VALUE_DIGITS) {
            return -1;
        }
        *value = *value << 4 | (uint64_t)hex_digit(start[digits]);
        digits++;
    }
    *text = start + digits;
    return digits == 0 || (digits > 1 && start[0] == '0') ? -1 : 0;
}

int ctest_token_read(const char *name, const char *token, ctest_draws_t *draws) {
    const char *at = token + sizeof g_version - 1;
    char sum[SUM_DIGITS + 2];
    g_read.count = 0;
    if (strncmp(token, g_version, sizeof g_version - 1) != 0) {
        return -1;
    }
    while (*at == '.') {
        at++;
        if (g_read.count == CTEST_DRAWS_MAX || read_hex(&at, &g_read.values[g_read.count]) != 0) {
            return -1;
        }
        g_read.count++;
    }
    (void)snprintf(sum, sizeof sum, "-%08" PRIx32, checksum(name, token, (size_t)(at - token)));
    if (strcmp(at, sum) != 0) {
        return -1;
    }
    *draws = g_read;
    return 0;
}
