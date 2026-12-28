set -eu
perl -0pi -e 's/\n#endif\n/\nvoid core_relay(const int32_t *value);\n__attribute__((warn_unused_result))\nint32_t core_kept(void);\n\n#endif\n/' core/core.h
cat >> core/core.c <<'EOT'

static const int32_t nothing = 0;
static const int32_t *kept_value = &nothing;
static void keep(const int32_t *value) {
    kept_value = value;
}
void core_relay(const int32_t *value) {
    keep(value);
}
int32_t core_kept(void) {
    return *kept_value;
}
EOT
cat >> util/util.c <<'EOT'

int32_t util_stash(int32_t seed);
int32_t util_stash(int32_t seed) {
    int32_t local = seed;
    core_relay(&local);
    return core_kept();
}
EOT
grep -q 'core_relay(&local);' util/util.c
grep -q '^    keep(value);' core/core.c
# The new functions of core have a test of their own (#31); util_stash has none.
bash "$CANARY_DIR/../_edit/change" <<'EOF'
--- a/core/core_test.c
+++ b/core/core_test.c
@@ -14,4 +14,12 @@
     CHECK_EQ_I64(t, core_sign(9), 1);
 }

-CTEST_SUITE("core", { "add", t_add }, { "sign", t_sign })
+static void t_relay(ctest_t *t)
+{
+    static const int32_t nine = 9;
+    CHECK_EQ_I64(t, core_kept(), 0);
+    core_relay(&nine);
+    CHECK_EQ_I64(t, core_kept(), 9);
+}
+
+CTEST_SUITE("core", { "add", t_add }, { "sign", t_sign }, { "relay", t_relay })
EOF
grep -q 't_relay' core/core_test.c
