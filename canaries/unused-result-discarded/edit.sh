set -eu
perl -0pi -e 's/    return total;\n/    (void)core_sign(total);\n    return total;\n/' util/util.c
grep -q '^    (void)core_sign(total);$' util/util.c
