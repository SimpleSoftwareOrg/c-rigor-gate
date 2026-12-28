set -eu
cat >> util/util.c <<'EOT'

static const int32_t *util_kept;
static void keep(const int32_t *value) {
    util_kept = value;
}
int32_t util_stash(int32_t seed);
int32_t util_stash(int32_t seed) {
    int32_t local = seed;
    int32_t before = util_kept == NULL ? 0 : *util_kept;
    keep(&local);
    return before;
}
EOT
grep -q 'keep(&local);' util/util.c
