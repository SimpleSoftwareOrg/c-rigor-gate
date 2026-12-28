set -eu
perl -0pi -e 's/__attribute__\(\(warn_unused_result\)\)\n(int32_t core_sign\(int32_t value\);)/$1/' core/core.h
[ "$(grep -c 'warn_unused_result' core/core.h)" = 1 ]
