set -eu
# Add a test function that waits a fixed time via nanosleep (#278).
bash "$CANARY_DIR/../_edit/change" <<'EOF'
--- a/util/util_test.c
+++ b/util/util_test.c
@@ -1,4 +1,6 @@
+#define _POSIX_C_SOURCE 200809L
 #include <stdlib.h>
+#include <time.h>

 #include "ctest/ctest.h"
 #include "util.h"
@@ -20,4 +22,9 @@
     free(ramp);
 }

-CTEST_SUITE("util", { "sum", t_sum }, { "ramp", t_ramp })
+static void t_wait(ctest_t *t) {
+    struct timespec pause = {0, 0};
+    CHECK_EQ_I64(t, nanosleep(&pause, NULL), 0);
+}
+
+CTEST_SUITE("util", { "sum", t_sum }, { "ramp", t_ramp }, { "wait", t_wait })
EOF
grep -q 'nanosleep' util/util_test.c
