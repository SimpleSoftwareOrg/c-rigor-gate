set -eu
cat >> util/util.c <<'EOT'

enum { UTIL_PICKED = 4 };
static size_t pick(const int32_t *values, size_t count, int32_t *picked, size_t room) {
    size_t total = 0;
    for (size_t i = 0; i < count; i++) {
        if (total < room) {
            picked[total] = values[i];
        }
        total++;
    }
    return total;
}
int64_t util_first_sum(const int32_t *values, size_t count);
int64_t util_first_sum(const int32_t *values, size_t count) {
    int32_t picked[UTIL_PICKED];
    int64_t sum = 0;
    size_t found = pick(values, count, picked, UTIL_PICKED);
    for (size_t i = 0; i < found; i++) {
        sum += picked[i];
    }
    return sum;
}
EOT
grep -q 'i < found; i++' util/util.c
