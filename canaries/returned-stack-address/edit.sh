set -eu
cat >> util/util.c <<'EOT'

static const int32_t *first(const int32_t *values) { return values; }
const int32_t *util_first(int32_t seed);
const int32_t *util_first(int32_t seed) {
    const int32_t local[2] = {seed, seed};
    return first(local);
}
EOT
grep -q 'return first(local);' util/util.c
