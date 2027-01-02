set -eu
F="$CANARY_DIR/../_fuzz/files"
mkdir parse
cp "$F/parse.h" parse/parse.h
cp "$F/parse_test.c" parse/parse_test.c
cp "$F/fixed.c" parse/parse.c
cp "$F/fz_call.c" parse/fz_fuzz.c
cp "$F/BUCK" parse/BUCK
# A definition that only the build of the fuzz target has: what the fuzzer runs must be the code that the other gates judge.
printf '\n#define FEATURE(x) (__has_feature(x))\n#if FEATURE(coverage_sanitizer)\nint (parse_other)(void);\nint (parse_other)(void)\n{\n    return 1;\n}\n#endif\n' >> parse/parse.c
