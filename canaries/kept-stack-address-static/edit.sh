set -eu
cat >> util/util.c <<'EOT'

struct util_view {
    const int32_t *value;
};
static void point(struct util_view *view, const int32_t *value) {
    view->value = value;
}
int32_t util_view_both(int32_t seed);
int32_t util_view_both(int32_t seed) {
    static const int32_t nine = 9;
    int32_t local = seed;
    struct util_view view = {&local};
    int32_t first = *view.value;
    point(&view, &nine);
    int32_t before = *view.value;
    point(&view, &local);
    return first + before - *view.value - *view.value;
}
EOT
grep -q 'point(&view, &nine);' util/util.c
# #31: util is mutated like every library, so its new code has a test of its own.
bash "$CANARY_DIR/../_edit/change" <<'EOF'
--- a/util/util_test.c
+++ b/util/util_test.c
@@ -20,4 +20,11 @@
     free(ramp);
 }

-CTEST_SUITE("util", { "sum", t_sum }, { "ramp", t_ramp })
+int32_t util_view_both(int32_t seed);
+
+static void t_view(ctest_t *t)
+{
+    CHECK_EQ_I64(t, util_view_both(4), 5);
+}
+
+CTEST_SUITE("util", { "sum", t_sum }, { "ramp", t_ramp }, { "view", t_view })
EOF
grep -q 't_view' util/util_test.c
