set -eu
# The status type of the product, a header parsed into it, and a sign that is an enum: a sign that is a negative literal would be refused.
cat > core/core.h <<'EOT'
#ifndef CORE_H
#define CORE_H

#include <stdint.h>

enum core_status { CORE_OK, CORE_REFUSED };
enum core_order { CORE_BELOW = -1, CORE_SAME, CORE_ABOVE };

struct core_hdr {
    int32_t version;
};

__attribute__((warn_unused_result))
int32_t core_add(int32_t a, int32_t b);
__attribute__((warn_unused_result))
enum core_order core_sign(int32_t value);
/* Reads the version from the first word of a header: refused when it is negative. */
__attribute__((warn_unused_result))
enum core_status core_parse_hdr(int32_t word, struct core_hdr *out);

#endif
EOT
cat > core/core.c <<'EOT'
#include "core.h"

int32_t core_add(int32_t a, int32_t b) { return a + b; }

enum core_order core_sign(int32_t value) {
    if (value < 0) {
        return CORE_BELOW;
    }
    if (value > 0) {
        return CORE_ABOVE;
    }
    return CORE_SAME;
}

enum core_status core_parse_hdr(int32_t word, struct core_hdr *out) {
    if (word < 0) {
        return CORE_REFUSED;
    }
    out->version = word;
    return CORE_OK;
}
EOT
# #31: core is mutated like every library, so its new code has a test of its own.
bash "$CANARY_DIR/../_edit/change" <<'EOF'
--- a/core/core_test.c
+++ b/core/core_test.c
@@ -14,4 +14,14 @@
     CHECK_EQ_I64(t, core_sign(9), 1);
 }
 
-CTEST_SUITE("core", { "add", t_add }, { "sign", t_sign })
+static void t_parse_hdr(ctest_t *t) {
+    struct core_hdr hdr = {7};
+    CHECK_EQ_I64(t, core_parse_hdr(-1, &hdr), CORE_REFUSED);
+    CHECK_EQ_I64(t, hdr.version, 7);
+    CHECK_EQ_I64(t, core_parse_hdr(0, &hdr), CORE_OK);
+    CHECK_EQ_I64(t, hdr.version, 0);
+    CHECK_EQ_I64(t, core_parse_hdr(5, &hdr), CORE_OK);
+    CHECK_EQ_I64(t, hdr.version, 5);
+}
+
+CTEST_SUITE("core", { "add", t_add }, { "sign", t_sign }, { "parse_hdr", t_parse_hdr })
EOF
grep -q '^enum core_status core_parse_hdr' core/core.h
