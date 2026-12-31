set -eu
# Add a product adapter that reads the real clock and a test with a simulated clock function named now (#278).
bash "$CANARY_DIR/../_edit/change" <<'EOF'
--- a/util/util.h
+++ b/util/util.h
@@ -11,4 +11,7 @@
 __attribute__((warn_unused_result))
 int *util_make_ramp(size_t count);

+__attribute__((warn_unused_result))
+int64_t util_clock_now(void);
+
 #endif
--- a/util/util.c
+++ b/util/util.c
@@ -1,4 +1,5 @@
 #include <stdlib.h>
+#include <time.h>

 #include "core/core.h"
 #include "util.h"
@@ -20,3 +21,11 @@
     }
     return ramp;
 }
+
+int64_t util_clock_now(void) {
+    struct timespec moment = {0};
+    if (timespec_get(&moment, TIME_UTC) != TIME_UTC) {
+        return 0;
+    }
+    return moment.tv_sec;
+}
--- a/util/util_test.c
+++ b/util/util_test.c
@@ -20,4 +20,14 @@
     free(ramp);
 }

-CTEST_SUITE("util", { "sum", t_sum }, { "ramp", t_ramp })
+static int64_t now(void) {
+    return 42;
+}
+
+static void t_sim_clock(ctest_t *t) {
+    int64_t (*sim)(void) = now;
+    CHECK_EQ_I64(t, sim(), 42);
+    CHECK(t, util_clock_now() > 0);
+}
+
+CTEST_SUITE("util", { "sum", t_sum }, { "ramp", t_ramp }, { "sim_clock", t_sim_clock })
EOF
grep -q 'util_clock_now' util/util.c
