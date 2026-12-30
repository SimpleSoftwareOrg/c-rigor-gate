set -eu
perl -0pi -e 's/#include <stdint.h>\n/#include <stddef.h>\n#include <stdint.h>\n/; s/\n#endif\n/\n__attribute__((warn_unused_result))\nsize_t core_pick(const int32_t *values, size_t count, int32_t *picked, size_t room);\n\n#endif\n/' core/core.h
cat >> core/core.c <<'EOT'

size_t core_pick(const int32_t *values, size_t count, int32_t *picked, size_t room) {
    for (size_t i = 0; i < count && i < room; i++) {
        picked[i] = values[i];
    }
    return count;
}
EOT
cat >> util/util.c <<'EOT'

enum { UTIL_PICKED = 4 };
int64_t util_first_sum(const int32_t *values, size_t count);
int64_t util_first_sum(const int32_t *values, size_t count) {
    int32_t picked[UTIL_PICKED];
    int64_t sum = 0;
    size_t found = core_pick(values, count, picked, UTIL_PICKED);
    for (size_t i = 0; i < found; i++) {
        sum += picked[i];
    }
    return sum;
}
EOT
grep -q 'core_pick(values, count, picked, UTIL_PICKED)' util/util.c
grep -q '^size_t core_pick(' core/core.h
grep -q '^    return count;' core/core.c
# The new function of core has a test of its own (#31); util_first_sum has none.
bash "$CANARY_DIR/../_edit/change" <<'EOF'
--- a/core/core_test.c
+++ b/core/core_test.c
@@ -14,4 +14,14 @@
     CHECK_EQ_I64(t, core_sign(9), 1);
 }

-CTEST_SUITE("core", { "add", t_add }, { "sign", t_sign })
+static void t_pick(ctest_t *t)
+{
+    static const int32_t values[3] = { 3, 5, 7 };
+    int32_t picked[3] = { 1, 1, 1 };
+    CHECK_EQ_I64(t, (int64_t)core_pick(values, 1, picked, 2), 1);
+    CHECK_EQ_I64(t, picked[0] * 100 + picked[1] * 10 + picked[2], 311);
+    CHECK_EQ_I64(t, (int64_t)core_pick(values, 3, picked, 2), 3);
+    CHECK_EQ_I64(t, picked[0] * 100 + picked[1] * 10 + picked[2], 351);
+}
+
+CTEST_SUITE("core", { "add", t_add }, { "sign", t_sign }, { "pick", t_pick })
EOF
grep -q 't_pick' core/core_test.c
