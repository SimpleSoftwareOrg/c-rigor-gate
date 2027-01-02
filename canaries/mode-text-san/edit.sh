set -eu
# A definition of the sanitizer build alone, written as a declarator in parentheses: the text of the modes is compared, not one spelling of a call.
printf '\n#define FEATURE(x) (__has_feature(x))\n#if FEATURE(address_sanitizer)\nint (core_other)(void);\nint (core_other)(void)\n{\n    return 1;\n}\n#endif\n' >> core/core.c
