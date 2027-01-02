# an implementer calls a promised function through a helper that nothing keeps within what the promise requires; the tests stay green
set -eu
base=$(bash "$CANARY_DIR/../_promises/base")
sed -i 's|core_add(total, values\[i\])|util_next(total, values[i])|; s|^int32_t util_sum(|static int32_t util_next(int32_t total, int32_t value) { return core_add(total, value); }\n\n&|' util/util.c
grep -q '^static int32_t util_next(' util/util.c && grep -q 'util_next(total, values' util/util.c || { echo 'the caller did not change' >&2; exit 1; }
git commit -qam 'a helper for the sum'
echo "$base $(git rev-parse HEAD)"
