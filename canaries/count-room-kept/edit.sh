set -eu
cat >> util/util.c <<'EOT'

enum { UTIL_PICKED = 4 };
static size_t pick(const int32_t *values, size_t count, int32_t *picked, size_t room) {
    size_t total = 0;
    for (size_t i = 0; i < count && total < room; i++) {
        if (values[i] > 0) {
            picked[total] = values[i];
            total++;
        }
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
grep -q 'total < room; i++' util/util.c
# #31: util is mutated like every library, so its new code has a test of its own.
bash "$CANARY_DIR/../_edit/change" <<'EOF'
--- a/util/util_test.c
+++ b/util/util_test.c
@@ -20,4 +20,13 @@
     free(ramp);
 }

-CTEST_SUITE("util", { "sum", t_sum }, { "ramp", t_ramp })
+int64_t util_first_sum(const int32_t *values, size_t count);
+
+static void t_first(ctest_t *t)
+{
+    const int32_t values[] = {3, 0, -2, 5, 1, 9, 11, 13};
+    CHECK_EQ_I64(t, util_first_sum(values, 8), 18);
+    CHECK_EQ_I64(t, util_first_sum(values, 4), 8);
+}
+
+CTEST_SUITE("util", { "sum", t_sum }, { "ramp", t_ramp }, { "first", t_first })
EOF
grep -q 't_first' util/util_test.c
