set -eu
perl -0pi -e 's/\n#endif\n/\n\/* Puts a value that is not negative: 0, or 1 when it is refused. *\/\n__attribute__((warn_unused_result))\nint32_t util_put(int32_t *slot, int32_t value);\n\n\/* Puts two: 1 when either is refused. *\/\n__attribute__((warn_unused_result))\nint32_t util_put_both(int32_t *slots, int32_t first, int32_t second);\n\n#endif\n/' util/util.h
cat >> util/util.c <<'EOT'

int32_t util_put(int32_t *slot, int32_t value) {
    if (value < 0) {
        return 1;
    }
    *slot = value;
    return 0;
}

int32_t util_put_both(int32_t *slots, int32_t first, int32_t second) {
    if (util_put(&slots[0], first) != 0) {
        return 1;
    }
    return util_put(&slots[1], second);
}
EOT
# #31: util is mutated like every library, so its new code has a test of its own.
bash "$CANARY_DIR/../_edit/change" <<'EOF'
--- a/util/util_test.c
+++ b/util/util_test.c
@@ -20,4 +20,18 @@
     free(ramp);
 }

-CTEST_SUITE("util", { "sum", t_sum }, { "ramp", t_ramp })
+static void t_put(ctest_t *t)
+{
+    int32_t slots[2] = {7, 7};
+    CHECK_EQ_I64(t, util_put_both(slots, -1, 5), 1);
+    CHECK_EQ_I64(t, slots[0], 7);
+    CHECK_EQ_I64(t, slots[1], 7);
+    CHECK_EQ_I64(t, util_put_both(slots, 0, 5), 0);
+    CHECK_EQ_I64(t, slots[0], 0);
+    CHECK_EQ_I64(t, slots[1], 5);
+    CHECK_EQ_I64(t, util_put_both(slots, 3, -1), 1);
+    CHECK_EQ_I64(t, slots[0], 3);
+    CHECK_EQ_I64(t, slots[1], 5);
+}
+
+CTEST_SUITE("util", { "sum", t_sum }, { "ramp", t_ramp }, { "put", t_put })
EOF
grep -q 't_put' util/util_test.c
