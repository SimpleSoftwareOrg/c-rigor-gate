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
