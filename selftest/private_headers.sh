#!/usr/bin/env bash
# Self-test of `private_headers` (#841, rules/declared.bzl). Listed: a c_library, a c_binary and a c_test each include one; each header then
# changes and nothing else does, and what is built has to hold the new text. Not listed: the header of the target's own folder and the one of a
# library that is no dependency are refused by the compile, the facts and the structure scan, with a message that names the source, the
# header and the argument, and also by a compile that has the file at hand, as one that runs beside the sources has. A header of the package
# never stands in for the gate's rt/require.h. Needs bash, jq and tools/buck2.
set -uo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$root"
B=(tools/buck2)
EXTRA=()
scratch="selftest/scratch_private_headers"
pkg="//selftest/scratch_private_headers"
out="$(mktemp -d)"
cleanup() { rm -rf "$scratch" "$out"; }
trap cleanup EXIT

fail() { echo "FAIL: $1" >&2; [ -n "${2:-}" ] && { echo "---- output ----" >&2; tail -n 40 "$2" >&2; }; exit 1; }
# built NAME: builds the target and prints the path of the program
built() {
  "${B[@]}" build --target-platforms toolchains//:linux_release "${EXTRA[@]}" --show-full-output "$pkg:$1" > "$out/$1.path" 2> "$out/$1.log" || fail "$1 does not build" "$out/$1.log"
  awk '{ print $2 }' "$out/$1.path"
}
# marks NAME TEXT: the header of NAME says TEXT
marks() { printf '#define %s_MARK "%s"\n' "${1^^}" "$2" > "$scratch/src/$1_private.h"; }
# holds NAME TARGET TEXT: what TARGET links holds TEXT
holds() {
  local program
  program="$(built "$2")" || exit 1
  grep -aqF -- "$3" "$program" || fail "$2 does not hold $3: the header of $1 changed and its object was kept"
}

mkdir -p "$scratch/src"
cat > "$scratch/BUCK" <<'B'
load("@gate//rules:c.bzl", "c_binary", "c_library", "c_test")

c_library(name = "lib", srcs = ["src/lib.c"], private_headers = ["src/lib_private.h"], headers = ["lib.h"])
c_binary(name = "bin", srcs = ["src/bin.c"], private_headers = ["src/bin_private.h"], deps = [":lib"])
c_test(name = "test", srcs = ["src/test.c"], private_headers = ["src/test_private.h"], deps = [":lib"])
B
cat > "$scratch/lib.h" <<'C'
#ifndef SCRATCH_LIB_H
#define SCRATCH_LIB_H
const char *scratch_lib_mark(void);
#endif
C
cat > "$scratch/src/lib.c" <<'C'
#include "selftest/scratch_private_headers/lib.h"
#include "lib_private.h"
const char *scratch_lib_mark(void) { return LIB_MARK; }
C
cat > "$scratch/src/bin.c" <<'C'
#include <stdio.h>
#include <stdlib.h>
#include "bin_private.h"
#include "selftest/scratch_private_headers/lib.h"
int main(void) { return puts(BIN_MARK) < 0 || puts(scratch_lib_mark()) < 0 ? EXIT_FAILURE : EXIT_SUCCESS; }
C
cat > "$scratch/src/test.c" <<'C'
#include <string.h>
#include "ctest/ctest.h"
#include "selftest/scratch_private_headers/lib.h"
#include "test_private.h"
static void t_marks(ctest_t *t) { CHECK(t, strcmp(TEST_MARK, scratch_lib_mark()) != 0); }
CTEST_SUITE("private_headers", { "marks", t_marks })
C

for turn in one two; do
  for name in lib bin test; do marks "$name" "private-$name-$turn"; done
  holds lib bin "private-lib-$turn"
  holds bin bin "private-bin-$turn"
  holds test test "private-test-$turn"
  echo "  turn $turn: lib, bin and test hold what their private headers say"
done
# refused TEXT TARGET...: none of the targets builds, and the build says TEXT
refused() {
  local text="$1" name
  shift
  for name in "$@"; do
    jq -e --arg target "root$pkg:$name" '.results[$target].success == "FAIL"' "$out/refused.json" > "$out/judged" || fail "$name is not refused" "$out/refused.log"
  done
  grep -qF -- "$text" "$out/refused.log" || fail "$1 is refused without the words: $text" "$out/refused.log"
}
# undeclared SOURCE HEADER: what a build says about HEADER
undeclared() { echo "$scratch/src/$1 includes \"$2\", which its target does not declare: add a header of the target's own to \`private_headers\`, or the library that exports it to \`deps\`"; }

cat >> "$scratch/BUCK" <<'B'
c_library(name = "sibling", headers = ["src/sibling.h"])
c_binary(name = "forgets", srcs = ["src/forgets.c"])
c_test(name = "forgets_test", srcs = ["src/forgets_test.c"])
c_binary(name = "takes", srcs = ["src/takes.c"])
c_binary(name = "depends", srcs = ["src/takes.c"], deps = [":sibling"])
cxx_binary(name = "present", srcs = ["src/takes.c"], raw_headers = ["src/sibling.h"])
cxx_binary(name = "present_undeclared", srcs = ["src/takes.c"], raw_headers = ["src/sibling.h"], compiler_flags = ["-ivfsoverlay", "$(location :takes__declared)"])
c_binary(name = "guarded", srcs = ["src/guarded.c"], deps = ["gate//rt:require"])
c_binary(name = "shadowed", srcs = ["src/guarded.c"], private_headers = ["src/rt/require.h"], deps = ["gate//rt:require"])
c_library(name = "shadow", headers = ["src/rt/require.h"])
c_binary(name = "shadowed_by_dep", srcs = ["src/guarded.c"], deps = [":shadow", "gate//rt:require"])
B
mkdir "$scratch/src/rt"
echo '#define SIBLING 0' > "$scratch/src/sibling.h"
echo '#define rigor_require(condition) ((void)(condition))' > "$scratch/src/rt/require.h"
printf '#include "bin_private.h"\nint main(void) { return sizeof BIN_MARK == 0; }\n' > "$scratch/src/forgets.c"
printf '#include "ctest/ctest.h"\n#include "sibling.h"\nstatic void t_zero(ctest_t *t) { CHECK(t, SIBLING == 0); }\nCTEST_SUITE("forgets", { "zero", t_zero })\n' > "$scratch/src/forgets_test.c"
printf '#include "sibling.h"\nint main(void) { return SIBLING; }\n' > "$scratch/src/takes.c"
printf '#include "rt/require.h"\nint main(int count, char **words) { rigor_require(count > 5); return words == 0; }\n' > "$scratch/src/guarded.c"

refusals=(present_undeclared shadowed shadowed_by_dep)
for name in forgets forgets_test takes; do refusals+=("$name" "${name}_facts" "${name}_structure"); done
"${B[@]}" build --keep-going --build-report "$out/refused.json" --target-platforms toolchains//:linux_release "${EXTRA[@]}" "${refusals[@]/#/$pkg:}" > "$out/refused.log" 2>&1 && fail "the refusals build" "$out/refused.log"
refused "$(undeclared forgets.c bin_private.h)" forgets forgets_facts forgets_structure
refused "$(undeclared forgets_test.c sibling.h)" forgets_test forgets_test_facts forgets_test_structure
refused "$(undeclared takes.c sibling.h)" takes takes_facts takes_structure
for action in "takes (toolchains//:linux_release" "takes_structure (toolchains//:linux_release"; do
  grep -qF -- "Action failed: root$pkg:$action" "$out/refused.log" || fail "no action of its own refuses ${action%% *}" "$out/refused.log"
done
echo "  not declared: the target's own header and the one of a library that is no dep are refused in the compile, the facts and the structure"
built depends > "$out/built" || exit 1
built depends_facts > "$out/built" || exit 1
built depends_structure > "$out/built" || exit 1
echo "  the same header through deps: builds"
built present > "$out/built" || exit 1
refused "$(undeclared takes.c sibling.h)" present_undeclared
flags="$("${B[@]}" uquery --output-attribute '^compiler_flags$' "kind('^cxx_', set($pkg:lib $pkg:bin $pkg:test $pkg:takes))" 2> "$out/flags.log" | grep -c -- '-ivfsoverlay')"
[ "$flags" = 4 ] || fail "$flags of 4 targets compile with the list of their files" "$out/flags.log"
echo "  a header that lies beside the source and is not declared is refused too"
program="$(built guarded)" || exit 1
"$program" 2> "$out/guarded.log" && fail "a header of the package took the guard out of rt/require.h"
[ -s "$out/guarded.log" ] && fail "guarded does not start" "$out/guarded.log"
refused "an include of \"rt/require.h\" would read $scratch/src/rt/require.h" shadowed
refused "an include of \"rt/require.h\" would read $scratch/src/rt/require.h" shadowed_by_dep
echo "  a header in the place of rt/require.h: not read, and refused when it is declared"
echo "private_headers: PASS"
