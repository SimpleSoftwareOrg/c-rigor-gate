set -eu
perl -0pi -e 's/    return total;\n/    core_sign(total);\n    return total;\n/' util/util.c
grep -q '^    core_sign(total);$' util/util.c
