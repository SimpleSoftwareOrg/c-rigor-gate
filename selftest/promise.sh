#!/usr/bin/env bash
# Self-test of c_promise (#868, #878, docs/promise.md): the rule, the PROMISE macro, reference comparisons, and the BUCK file
# check on the fixtures of selftest/promise/promises and selftest/promise/utf8. Green promises pass for conv_size_to_u16,
# conv_u64_to_u8, and utf8_count_fast; red promises fail for an off-by-one limit, writing *out on failure, a requires that is
# never true, a requires met by fewer than a quarter of drawn inputs, and a planted fault in the last block of utf8_count_fast_buggy.
# Also checks that c_promise is refused outside a package named `promises`, that a product target cannot depend on a c_promise,
# and that the same seed gives identical bytes twice.
# Needs bash, jq and tools/buck2. Scratch lives under selftest/scratch_promise and $TMPDIR.
# Usage: selftest/promise.sh
set -uo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$root"
REL=toolchains//:linux_release
SAN=toolchains//:linux_san
scratch="selftest/scratch_promise"
P="//selftest/scratch_promise"
out="$(mktemp -d)"
trap 'rm -rf "$scratch" "$out"' EXIT

step=0
fail() { echo "FAIL [$step]: $1" >&2; [ -n "${2:-}" ] && { echo "---- output ----" >&2; tail -n 40 "$2" >&2; }; exit 1; }
begin() { step=$((step + 1)); echo "[$step] $1 (at ${SECONDS}s)"; }
tool() { bash selftest/tool.sh "$@"; }
run() { local log="$1"; shift; tools/buck2 "$@" 2>&1 | sed 's/\x1b\[[0-9;]*m//g' > "$log"; return "${PIPESTATUS[0]}"; }
build_out() {
  local log="$out/build.log" file
  run "$log" build --target-platforms "$2" "$3" --show-output || fail "$3 does not build" "$log"
  file="$(awk '/buck-out/ {print $2}' "$log" | tail -1)"
  [ -f "$file" ] || fail "no file of $3" "$log"
  printf -v "$1" '%s' "$file"
}
is_red() {
  local plat="$1" target="$2" log="$out/red.log" text; shift 2
  ! run "$log" build --target-platforms "$plat" "$target" || fail "$target builds"
  for text; do grep -qF -- "$text" "$log" || fail "$target is red without: $text" "$log"; done
}

rm -rf "$scratch"
mkdir -p "$scratch"
cp -R selftest/promise/promises "$scratch/promises"
cp -R selftest/promise/utf8 "$scratch/utf8"

begin "green promises pass in release and san"
for plat in "$REL" "$SAN"; do
  build_out results "$plat" "$P/promises:conv_promises_results"
  tool passed "$results" conv_promises/conv_size_to_u16 conv_promises/conv_u64_to_u8 || fail "conv_promises in $plat: $(cat "$results")"
done

begin "red promises fail for their own reasons"
build_out wrong_limit "$REL" "$P/promises:red_wrong_limit_results"
tool tests '[.[]] | length == 1 and .[0].status == "fail" and (.[0].reason | contains("buggy_size_to_u16_ensures")) and (.[0].reason | contains("--replay buggy_size_to_u16"))' "$wrong_limit" || fail "red_wrong_limit: $(cat "$wrong_limit")"

build_out writes_out "$REL" "$P/promises:red_writes_out_results"
tool tests '[.[]] | length == 1 and .[0].status == "fail" and (.[0].reason | contains("buggy_u64_to_u8_ensures")) and (.[0].reason | contains("--replay buggy_u64_to_u8"))' "$writes_out" || fail "red_writes_out: $(cat "$writes_out")"

build_out never_req "$REL" "$P/promises:red_never_requires_results"
tool tests '[.[]] | length == 1 and .[0].status == "fail" and (.[0].reason | contains("the promise was not tested: only 0 of 100 cases met requires"))' "$never_req" || fail "red_never_requires: $(cat "$never_req")"

build_out few_req "$REL" "$P/promises:red_few_requires_results"
tool tests '[.[]] | length == 1 and .[0].status == "fail" and (.[0].reason | contains("the promise was not tested:"))' "$few_req" || fail "red_few_requires: $(cat "$few_req")"

begin "green reference promise passes in release and san"
for plat in "$REL" "$SAN"; do
  build_out results "$plat" "$P/promises:utf8_promises_results"
  tool passed "$results" utf8_promises/utf8_count_fast || fail "utf8_promises in $plat: $(cat "$results")"
done

begin "red reference promise fails on the planted last-block fault"
build_out utf8_red "$REL" "$P/promises:red_utf8_last_block_results"
tool tests '[.[]] | length == 1 and .[0].status == "fail" and (.[0].reason | contains("utf8_count_fast_buggy_ensures")) and (.[0].reason | contains("--replay utf8_count_fast_buggy"))' "$utf8_red" || fail "red_utf8_last_block: $(cat "$utf8_red")"

begin "same seed gives the same bytes twice"
build_out prog "$REL" "$P/promises:conv_promises"
for try in 1 2; do
  "$prog" --seed 1 --out "$out/try$try.jsonl" 2> "$out/try$try.log" || fail "run $try failed" "$out/try$try.log"
done
cmp "$out/try1.jsonl" "$out/try2.jsonl" && cmp "$out/try1.log" "$out/try2.log" || fail "two runs with seed 1 differ"

begin "facts and structure facts say c_test (c_promise is a thin layer over c_test)"
build_out facts "$REL" "$P/promises:conv_promises_facts"
tool holds '.kind == "c_test"' "$facts" || fail "facts kind"
build_out structure "$REL" "$P/promises:conv_promises_structure"
tool holds '.kind == "c_test"' "$structure" || fail "structure kind"

begin "c_promise is accepted in promises and refused outside it by both the macro and buckfiles"
mkdir -p "$scratch/outside"
printf '%s\n' 'load("@gate//rules:c.bzl", "c_promise")' 'c_promise(name = "bad", srcs = ["conv_promises.c"])' > "$scratch/outside/BUCK"
cp selftest/promise/promises/conv_promises.c "$scratch/outside/conv_promises.c"
is_red "$REL" "$P/outside:bad" "c_promise: must stand in a package named \`promises\`"

mkdir -p "$out/tree/promises" "$out/tree/other"
cp selftest/promise/promises/BUCK "$out/tree/promises/BUCK"
gate/rigor buckfiles --root "$out/tree" --out "$out/buckfiles.json" > "$out/buckfiles.log" 2>&1 || fail "promises BUCK refused" "$out/buckfiles.log"
tool holds '.findings == []' "$out/buckfiles.json" || fail "findings for promises BUCK: $(cat "$out/buckfiles.json")"

printf '%s\n' 'load("@gate//rules:c.bzl", "c_promise")' 'c_promise(name = "bad", srcs = ["bad.c"])' > "$out/tree/other/BUCK"
! gate/rigor buckfiles --root "$out/tree" --out "$out/buckfiles.json" > "$out/buckfiles.log" 2>&1 || fail "outside c_promise accepted"
tool holds '[.findings[].rule] == ["promise-location"]' "$out/buckfiles.json" || fail "outside c_promise wrong finding: $(cat "$out/buckfiles.json")"

begin "product target depending on a c_promise is refused by buckfiles"
mkdir -p "$out/link_tree/promises" "$out/link_tree/app"
cp selftest/promise/promises/BUCK "$out/link_tree/promises/BUCK"
printf '%s\n' 'load("@gate//rules:c.bzl", "c_library")' 'c_library(name = "app", srcs = ["app.c"], deps = ["//promises:utf8_promises"])' > "$out/link_tree/app/BUCK"
! gate/rigor buckfiles --root "$out/link_tree" --out "$out/link_buckfiles.json" > "$out/link_buckfiles.log" 2>&1 || fail "product depending on c_promise accepted"
tool holds '[.findings[] | select(.path == "app/BUCK") | {rule, why}] == [{"rule": "bad-argument", "why": "test-target"}]' "$out/link_buckfiles.json" || fail "product depending on c_promise wrong finding: $(cat "$out/link_buckfiles.json")"

echo "elapsed ${SECONDS}s"
echo "promise selftest: all $step steps passed"
