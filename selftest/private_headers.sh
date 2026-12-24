#!/usr/bin/env bash
# Self-test: a header that no rule exports is an input of the compiles of its package all the same. A c_library, a c_binary and a c_test
# each include one; each header then changes and nothing else does, and what is built has to hold the new text. An action that runs
# with its declared inputs only fails without this; one that runs beside the sources kept the old object. Needs only bash and tools/buck2.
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

c_library(name = "lib", srcs = ["src/lib.c"], headers = ["lib.h"])
c_binary(name = "bin", srcs = ["src/bin.c"], deps = [":lib"])
c_test(name = "test", srcs = ["src/test.c"], deps = [":lib"])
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
echo "private_headers: PASS"
