set -eu
# Add a test function that reads the real clock via timespec_get (#278).
bash "$CANARY_DIR/../_edit/change" <<'EOF'
--- a/util/util_test.c
+++ b/util/util_test.c
@@ -1,4 +1,5 @@
 #include <stdlib.h>
+#include <time.h>

 #include "ctest/ctest.h"
 #include "util.h"
@@ -20,4 +21,9 @@
     free(ramp);
 }

-CTEST_SUITE("util", { "sum", t_sum }, { "ramp", t_ramp })
+static void t_clock(ctest_t *t) {
+    struct timespec moment = {0};
+    CHECK_EQ_I64(t, timespec_get(&moment, TIME_UTC), TIME_UTC);
+}
+
+CTEST_SUITE("util", { "sum", t_sum }, { "ramp", t_ramp }, { "clock", t_clock })
EOF
grep -q 'timespec_get' util/util_test.c
