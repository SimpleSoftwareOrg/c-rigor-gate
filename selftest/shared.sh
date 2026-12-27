#!/usr/bin/env bash
# Self-test of c_shared: a library becomes one shared object that a test opens with dlopen, two builds in two folders give the same bytes,
# and each wrong library is refused with the name of what is wrong. Needs only bash and Buck2.
# SHARED_PRODUCT=DIR: a product whose cell `gate` is this checkout; by default this checkout itself. SHARED_BUCK2: the Buck2 command.
set -uo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "${SHARED_PRODUCT:-$root}" || exit 1
read -ra buck <<< "${SHARED_BUCK2:-$root/tools/buck2}"
dl=(-c "rigor.dl_packages=selftest_shared/ok selftest_shared/again/ok")
out="$(mktemp -d)"
cleanup() { rm -rf selftest_shared "$out"; }
trap cleanup EXIT
fail() { echo "FAIL: $1" >&2; tail -n 40 "$2" >&2; exit 1; }
build() { local log=$1 mode=$2; shift 2; "${buck[@]}" build --target-platforms "toolchains//:linux_$mode" "$@" > "$log" 2>&1; }

product() { # product DIR: a small library, its shared object and the test that opens it
  mkdir -p "$1"
  cat > "$1/BUCK" <<'B'
load("@gate//rules:c.bzl", "c_library", "c_shared", "c_test")

c_library(name = "part", srcs = ["part.c"], headers = ["part.h"])
c_shared(name = "part_file", deps = [":part"], symbol = "part_table", max_bytes = 8192)
c_library(name = "load", srcs = ["load.c"], headers = ["load.h"], system_libs = ["dl"])
c_test(name = "part_test", srcs = ["part_test.c"], deps = [":load", ":part_file_bytes"])
B
  cat > "$1/part.h" <<'C'
#ifndef PART_H
#define PART_H
typedef struct part_row {
    const char *name;
    int (*add)(int left, int right);
} part_row;
extern const part_row part_table;
#endif
C
  sed "s|DIR|$1|" > "$1/part.c" <<'C'
#include "DIR/part.h"
static int part_add(int left, int right) { return left + right; }
const part_row part_table = {"part", part_add};
C
  cat > "$1/load.h" <<'C'
#ifndef LOAD_H
#define LOAD_H
#include <stddef.h>
const void *load_symbol(const unsigned char *bytes, size_t size, const char *symbol);
#endif
C
  sed "s|DIR|$1|" > "$1/load.c" <<'C'
#define _GNU_SOURCE
#include "DIR/load.h"
#include <dlfcn.h>
#include <stdio.h>
#include <sys/mman.h>
#include <unistd.h>
const void *load_symbol(const unsigned char *bytes, size_t size, const char *symbol) {
    char path[64];
    int file = memfd_create("part", 0);
    if (file < 0 || write(file, bytes, size) != (ssize_t)size) return NULL;
    if (snprintf(path, sizeof path, "/proc/self/fd/%d", file) < 0) return NULL;
    void *opened = dlopen(path, RTLD_NOW | RTLD_LOCAL | RTLD_NODELETE);
    return opened == NULL ? NULL : dlsym(opened, symbol);
}
C
  sed "s|DIR|$1|" > "$1/part_test.c" <<'C'
#include "DIR/load.h"
#include "DIR/part_file_bytes.h"
#include "ctest/ctest.h"
typedef struct row {
    const char *name;
    int (*add)(int left, int right);
} row;
static void t_opens(ctest_t *t) {
    const row *found = load_symbol(part_file_bytes, part_file_bytes_len, "part_table");
    CHECK(t, found != NULL);
    if (found == NULL) return;
    CHECK_EQ_I64(t, found->add(2, 3), 5);
    CHECK_EQ_I64(t, found->name[0], 'p');
}
static void t_hides(ctest_t *t) { CHECK(t, load_symbol(part_file_bytes, part_file_bytes_len, "part_add") == NULL); }
CTEST_SUITE("part", {"opens", t_opens}, {"hides", t_hides})
C
}

cell="$(sed -n '/^\[cells\]/,/^\[cell_aliases\]/s/^ *\([a-z]*\) = \.$/\1/p' .buckconfig)"
for place in selftest_shared/ok selftest_shared/again/ok; do product "$place"; done
for mode in release san; do
  build "$out/$mode" "$mode" "${dl[@]}" --out "$out/$mode.results" "$cell//selftest_shared/ok:part_test_results" || fail "the test did not build in $mode" "$out/$mode"
  results=$(find "$out/$mode.results" -type f -name '*.jsonl' -o -type f -path "$out/$mode.results" | head -1)
  [ "$(grep -c '"pass"' "$results")" = 2 ] || fail "opening the file failed in $mode" "$results"
  echo "opened with dlopen and called in $mode"
done
for place in ok again/ok; do
  build "$out/log" release "${dl[@]}" --out "$out/${place%%/*}.sum" "$cell//selftest_shared/$place:part_file[sha256]" || fail "no digest of $place" "$out/log"
done
cmp -s "$out/ok.sum" "$out/again.sum" || fail "two folders, two digests" <(cat "$out/ok.sum" "$out/again.sum")
echo "the same digest in two folders: $(cat "$out/ok.sum")"

mkdir -p selftest_shared/bad
cat > selftest_shared/bad/BUCK <<'B'
load("@gate//rules:c.bzl", "c_library", "c_shared")

[
    [
        c_library(name = part, srcs = [part + ".c"]),
        c_shared(name = part + "_file", deps = [":" + part], symbol = "shown", max_bytes = 8192),
    ]
    for part in ["asks", "deep", "state", "zero", "thread", "early", "ifunc", "inner", "large", "absent"]
]
c_library(name = "needs", srcs = ["deep.c"], system_libs = ["pthread"])
c_shared(name = "needs_file", deps = [":needs"], symbol = "shown", max_bytes = 8192)
B
mkdir -p selftest_shared/bad_dl
printf 'load("@gate//rules:c.bzl", "c_library")\nc_library(name = "opens", srcs = ["opens.c"], system_libs = ["dl"])\n' > selftest_shared/bad_dl/BUCK
echo 'int opens_none(void); int opens_none(void) { return 0; }' > selftest_shared/bad_dl/opens.c
cd selftest_shared/bad || exit 1
echo '#include <stdlib.h>
void *shown(void); void *shown(void) { return malloc(8); }' > asks.c
echo '#include <stdio.h>
static int inner(int number) { return puts(number ? "one" : "two"); }
int shown(int number); int shown(int number) { return inner(number); }' > deep.c
echo 'static int counted_up = 7; int shown(void); int shown(void) { return ++counted_up; }' > state.c
echo 'static int counted_zero; int shown(void); int shown(void) { return ++counted_zero; }' > zero.c
echo 'static _Thread_local int counted_thread; int shown(void); int shown(void) { return ++counted_thread; }' > thread.c
echo 'int shown(void); int shown(void) { return 0; }
__attribute__((constructor, used)) static void before(void) { __asm__ volatile("nop"); }' > early.c
echo 'static int one(void) { return 1; }
static int (*choose(void))(void) { return one; }
int shown(void) __attribute__((ifunc("choose")));' > ifunc.c
echo 'static int one(void) { return 1; }
static int (*choose(void))(void) { return one; }
static int hidden(void) __attribute__((ifunc("choose")));
int shown(void); int shown(void) { return hidden(); }' > inner.c
echo 'extern const unsigned char shown[9000]; const unsigned char shown[9000] = {1, [8999] = 2};' > large.c
echo 'int other(void); int other(void) { return 0; }' > absent.c
cd ../.. || exit 1
refused() { # refused TARGET WORDS
  if build "$out/${1/:/_}.log" release "$cell//selftest_shared/$1"; then fail "$1 was built" "$out/${1/:/_}.log"; fi
  grep -qF -- "$2" "$out/${1/:/_}.log" || fail "$1 was refused for another reason than: $2" "$out/${1/:/_}.log"
  echo "refused: $1 ($2)"
}
refused bad:asks_file 'it asks for malloc;'
refused bad:deep_file 'it asks for puts;'
refused bad:state_file 'the section .data with counted_up'
refused bad:zero_file 'the section .bss with counted_zero'
refused bad:thread_file 'the section .tbss'
refused bad:early_file 'the section .init_array'
refused bad:ifunc_file 'when it is loaded (ifunc): shown'
refused bad:inner_file 'when it is loaded (ifunc)'
refused bad:large_file 'max_bytes is 8192'
refused bad:absent_file "to symbol 'shown' failed: symbol not defined"
refused bad:needs_file 'links system libraries or flags'
refused bad_dl:opens 'dl_packages does not name its package'

# What the link itself never makes (it takes no library and hides all but one symbol) is shown to the check by stand-ins for its tools.
printf '#!/bin/sh\n[ "$1" != -p ] || cat "%s/private"\n' "$out" > "$out/objdump"
printf '#!/bin/sh\ncase "$*" in *--defined-only*) cat "%s/shown" ;; esac\n' "$out" > "$out/nm"
chmod +x "$out/objdump" "$out/nm"
told() { # told WORDS: the check refuses what lies in private and shown, with these words
  if bash "$root/gate/rigor_lib/shared_check.sh" "$out/objdump" "$out/nm" true release shown 8192 "$out/nm" "$out/made" "$out/sum" 2> "$out/told"; then fail "the check took: $1" "$out/told"; fi
  grep -qF -- "$1" "$out/told" || fail "the check did not say: $1" "$out/told"
  [ "$(wc -l < "$out/told")" = 1 ] || fail "more than one fault told for: $1" "$out/told"
  echo "refused: $1"
}
echo '   RELRO off' > "$out/private"; printf 'second\nshown\n' > "$out/shown"
told 'it shows second shown , not exactly shown'
echo shown > "$out/shown"; printf '   RELRO off\n  NEEDED  libm.so.6\n' > "$out/private"
told 'it needs the library libm.so.6'
printf '   RELRO off\n  RUNPATH  /somewhere\n' > "$out/private"
told 'it has the RUNPATH /somewhere'
: > "$out/private"
told 'no RELRO'
echo "shared: all good"
