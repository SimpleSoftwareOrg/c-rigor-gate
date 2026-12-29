#!/usr/bin/env bash
# Self-test of `rigor objection` (#875): a small product with a witness and one right and one wrong promise,
# all five answer words, a witness that prints and one that hangs. Needs bash, git, jq, tools/buck2 and the RE farm.
# Usage: selftest/objection.sh
set -uo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$root"
out="$(mktemp -d)"
scratch="$out/scratch"
trap 'if [ "${RIGOR_GRADE_KEEP:-0}" = 1 ]; then echo "kept $out"; else rm -rf "$out"; fi' EXIT
step=0
fail() { echo "FAIL [$step]: $1" >&2; [ -n "${2:-}" ] && { echo "---- output ----" >&2; tail -n 40 "$2" >&2; }; exit 1; }
begin() { step=$((step + 1)); echo "[$step] $1"; }
export GIT_CONFIG_GLOBAL=/dev/null GIT_CONFIG_NOSYSTEM=1 GIT_TERMINAL_PROMPT=0
export GIT_AUTHOR_NAME=selftest GIT_AUTHOR_EMAIL=selftest@example.invalid
export GIT_COMMITTER_NAME=selftest GIT_COMMITTER_EMAIL=selftest@example.invalid

rm -rf "$scratch"
mkdir -p "$scratch/repo/core/promises" "$scratch/witness/files/core" "$scratch/witness-print/files/core" "$scratch/witness-hang/files/core"
repo="$scratch/repo"
cat > "$scratch/product.toml" <<'TOML'
name = "objection"

[layout]
include = ["core/**"]
exclude = []
TOML
cat > "$scratch/policy.toml" <<'TOML'
[global]
deny = []
trusted = []

[module."//core:core"]
impl = ["core/core.c"]
allow = []
exports = ["core_add", "core_sub"]
TOML
cat > "$repo/core/core.h" <<'C'
#ifndef CORE_H
#define CORE_H
#include <stdint.h>
int32_t core_add(int32_t a, int32_t b);
int32_t core_sub(int32_t a, int32_t b);
#endif
C
cat > "$repo/core/core.c" <<'C'
#include "core.h"
int32_t core_add(int32_t a, int32_t b) { return a + b; }
int32_t core_sub(int32_t a, int32_t b) { return a - b; }
C
cat > "$repo/core/BUCK" <<'BUCK'
load("@gate//rules:c.bzl", "c_library")
c_library(name = "core", srcs = ["core.c"], headers = ["core.h"], visibility = ["//core/promises:"])
BUCK
cat > "$repo/core/promises/p.c" <<'C'
#include "ctest/promise.h"
#include "core/core.h"
#include <stdint.h>

struct core_add_given { int32_t a; int32_t b; };
struct core_add_got { int32_t result; };
static bool core_add_requires(const struct core_add_given *given) { (void)given; return true; }
static bool core_add_ensures(const struct core_add_given *given, const struct core_add_got *got) {
    return got->result == given->a + given->b;
}
static void core_add_run(const struct core_add_given *given, struct core_add_got *got) {
    got->result = core_add(given->a, given->b);
}
static void core_add_draw(ctest_draw_t *draw, struct core_add_given *given) {
    (void)draw;
    given->a = 1;
    given->b = 2;
}
PROMISE(core_add)

struct core_sub_given { int32_t a; int32_t b; };
struct core_sub_got { int32_t result; };
static bool core_sub_requires(const struct core_sub_given *given) {
    return given->a >= 0 && given->b >= 0;
}
static bool core_sub_ensures(const struct core_sub_given *given, const struct core_sub_got *got) {
    return got->result == given->a - given->b + 1;
}
static void core_sub_run(const struct core_sub_given *given, struct core_sub_got *got) {
    got->result = core_sub(given->a, given->b);
}
static void core_sub_draw(ctest_draw_t *draw, struct core_sub_given *given) {
    (void)draw;
    given->a = 2;
    given->b = 1;
}
PROMISE(core_sub)

CTEST_SUITE("objection_promises", { "core_add", t_core_add }, { "core_sub", t_core_sub })
C
cat > "$repo/core/promises/BUCK" <<'BUCK'
load("@gate//rules:c.bzl", "c_promise")
c_promise(name = "p", srcs = ["p.c"], deps = ["//core:core"])
BUCK
git -C "$repo" init -q
git -C "$repo" add -A
git -C "$repo" commit -q -m base
base="$(git -C "$repo" rev-parse HEAD)"
branch="$(git -C "$repo" branch --show-current)"
git -C "$repo" checkout -q -b changed
printf '\n/* changed promise */\n' >> "$repo/core/promises/p.c"
git -C "$repo" add -A
git -C "$repo" commit -q -m changed
changed="$(git -C "$repo" rev-parse HEAD)"
git -C "$repo" checkout -q "$branch"
make_witness() { # make_witness DIR BODY
  printf 'product = "objection"\n\n[module."//core:core"]\norigin = "selftest"\nwritten_against = "%s"\n' "$base" > "$1/witness.toml"
  printf '%s\n' "$2" > "$1/files/core/core.c"
}
make_witness "$scratch/witness" '#include "core.h"
int32_t core_add(int32_t a, int32_t b) { return a + b; }
int32_t core_sub(int32_t a, int32_t b) { return a - b; }'
make_witness "$scratch/witness-print" '#include "core.h"
#include <stdio.h>
int32_t core_add(int32_t a, int32_t b) { puts("OBJECTION-PRINT"); fputs("OBJECTION-ERR\n", stderr); return a + b; }
int32_t core_sub(int32_t a, int32_t b) { puts("OBJECTION-PRINT"); fputs("OBJECTION-ERR\n", stderr); return a - b; }'
make_witness "$scratch/witness-hang" '#include "core.h"
int32_t core_add(int32_t a, int32_t b) { for (;;) { (void)a; (void)b; } }
int32_t core_sub(int32_t a, int32_t b) { for (;;) { (void)a; (void)b; } }'

objection() { # objection NAME HEAD WITNESS FILE LEDGER
  local log="$out/$1.log" code=0
  gate/rigor objection --product-repo "$repo" --base "$base" --head "$2" --witness "$3" --objection "$4" \
    --product "$scratch/product.toml" --ledger "$5" --work "$scratch/work-$1" --out "$scratch/answer-$1" > "$log" 2>&1 || code=$?
  LAST_LOG="$log"
  [ "$code" = 0 ] || fail "$1 exited with $code" "$log"
}
check_word() { # check_word NAME WORD
  local want="$out/want"
  printf '%s\n' "$2" > "$want"
  cmp "$want" "$scratch/answer-$1" || fail "$1 is not $2"
  [ "$(wc -c < "$scratch/answer-$1")" = "$(( ${#2} + 1 ))" ] || fail "$1 answer has extra bytes"
}
write_obj() { # write_obj NAME FUNCTION GIVEN
  printf '{"path":"core/promises/p.c","function":"%s","given":%s}\n' "$2" "$3" > "$scratch/obj-$1.json"
}

begin "each word: outside, confirmed, not-confirmed, error, bad-objection"
write_obj outside core_sub '{"a":-1,"b":2}'
objection outside "$base" "$scratch/witness" "$scratch/obj-outside.json" "$scratch/ledger-outside"
check_word outside outside
write_obj confirmed core_sub '{"a":5,"b":2}'
objection confirmed "$base" "$scratch/witness" "$scratch/obj-confirmed.json" "$scratch/ledger-confirmed"
check_word confirmed confirmed
write_obj notconf core_add '{"a":2,"b":3}'
objection notconf "$base" "$scratch/witness" "$scratch/obj-notconf.json" "$scratch/ledger-notconf"
check_word notconf not-confirmed
write_obj bad core_missing '{"a":2,"b":3}'
objection bad "$base" "$scratch/witness" "$scratch/obj-bad.json" "$scratch/ledger-bad"
check_word bad bad-objection
[ "$(wc -l < "$scratch/ledger-bad")" = 0 ] || fail "bad-objection wrote the ledger"
write_obj error core_add '{"a":2,"b":3}'
objection error "$base" "$scratch/witness-hang" "$scratch/obj-error.json" "$scratch/ledger-error"
check_word error error

begin "the head that changed the promise file is bad-objection"
write_obj headchanged core_add '{"a":2,"b":3}'
objection headchanged "$changed" "$scratch/witness" "$scratch/obj-headchanged.json" "$scratch/ledger-headchanged"
check_word headchanged bad-objection

begin "a witness that prints leaves only the word"
write_obj print core_sub '{"a":5,"b":2}'
objection print "$base" "$scratch/witness-print" "$scratch/obj-print.json" "$scratch/ledger-print"
check_word print confirmed
! grep -q "OBJECTION-PRINT\|OBJECTION-ERR" "$LAST_LOG" || fail "the witness output reached the command output" "$LAST_LOG"

echo "selftest/objection.sh: all passed"
