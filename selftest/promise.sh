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
mkdir -p "$scratch/utf8"
cp -R selftest/promise/promises "$scratch/promises"
cp selftest/promise/utf8/*.c selftest/promise/utf8/*.h "$scratch/utf8/"
printf '%s\n' 'int selftest_promise_self(void) {' '    return 0;' '}' > "$scratch/self.c"
printf '%s\n' 'load("@gate//rules:c.bzl", "c_library")' \
  'c_library(name = "self", srcs = ["self.c"], visibility = ["PUBLIC"])' \
  'c_library(name = "conv", srcs = ["self.c"], exported_deps = ["gate//rt:conv"], visibility = ["PUBLIC"])' \
  'c_library(name = "utf8_count", srcs = ["utf8/utf8_count.c"], headers = ["utf8/utf8_count.h"], visibility = ["PUBLIC"])' \
  'c_library(name = "utf8_count_buggy", srcs = ["utf8/utf8_count_buggy.c"], headers = ["utf8/utf8_count_buggy.h"], visibility = ["PUBLIC"])' > "$scratch/BUCK"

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

begin "facts say c_promise with its functions, module, bound and proved flag; structure facts say c_test"
build_out facts "$REL" "$P/promises:conv_promises_facts"
tool holds '.kind == "c_promise" and .promise.functions == ["conv_size_to_u16", "conv_u64_to_u8"] and .promise.module == "//selftest/scratch_promise:conv" and .promise.proved == true and .promise.unwind == 16 and .promise.sources == ["selftest/scratch_promise/promises/conv_promises.c"]' "$facts" || fail "facts promise: $(cat "$facts")"
build_out utf8_facts "$REL" "$P/promises:utf8_promises_facts"
tool holds '.promise.functions == ["utf8_count_fast"] and .promise.module == "//selftest/scratch_promise:utf8_count" and .promise.proved == false and .promise.unwind == null' "$utf8_facts" || fail "utf8 facts promise: $(cat "$utf8_facts")"
build_out alias_facts "$REL" "$P/promises:alias_promises_facts"
tool holds '.promise.functions == ["alias_value"] and .promise.module == "//selftest/scratch_promise:self" and .promise.proved == false and .promise.unwind == null' "$alias_facts" || fail "alias facts promise: $(cat "$alias_facts")"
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

begin "c_promise needs exactly one dependency in the package that holds its promises directory"
mkdir -p "$scratch/bad_none/promises" "$scratch/bad_many/promises"
cp selftest/promise/promises/red_never_requires.c "$scratch/bad_none/promises/bad.c"
printf '%s\n' 'load("@gate//rules:c.bzl", "c_promise")' 'c_promise(name = "bad", srcs = ["bad.c"])' > "$scratch/bad_none/promises/BUCK"
is_red "$REL" "$P/bad_none/promises:bad" "needs exactly one dependency in the package that holds its"
printf '%s\n' 'int one(void) { return 1; }' > "$scratch/bad_many/one.c"
printf '%s\n' 'int two(void) { return 2; }' > "$scratch/bad_many/two.c"
printf '%s\n' 'load("@gate//rules:c.bzl", "c_library")' 'c_library(name = "one", srcs = ["one.c"])' 'c_library(name = "two", srcs = ["two.c"])' > "$scratch/bad_many/BUCK"
cp selftest/promise/promises/red_never_requires.c "$scratch/bad_many/promises/bad.c"
printf '%s\n' 'load("@gate//rules:c.bzl", "c_promise")' 'c_promise(name = "bad", srcs = ["bad.c"], deps = ["//selftest/scratch_promise/bad_many:one", "//selftest/scratch_promise/bad_many:two"])' > "$scratch/bad_many/promises/BUCK"
is_red "$REL" "$P/bad_many/promises:bad" "needs exactly one dependency in the package that holds its"

begin "product target depending on a c_promise is refused by buckfiles"
mkdir -p "$out/link_tree/promises" "$out/link_tree/app"
cp selftest/promise/promises/BUCK "$out/link_tree/promises/BUCK"
printf '%s\n' 'load("@gate//rules:c.bzl", "c_library")' 'c_library(name = "app", srcs = ["app.c"], deps = ["//promises:utf8_promises"])' > "$out/link_tree/app/BUCK"
! gate/rigor buckfiles --root "$out/link_tree" --out "$out/link_buckfiles.json" > "$out/link_buckfiles.log" 2>&1 || fail "product depending on c_promise accepted"
tool holds '[.findings[] | select(.path == "app/BUCK") | {rule, why}] == [{"rule": "bad-argument", "why": "test-target"}]' "$out/link_buckfiles.json" || fail "product depending on c_promise wrong finding: $(cat "$out/link_buckfiles.json")"

begin "prover verdict: proved"
build_out proof_ok "$REL" "$P/promises:conv_promises_proof"
tool holds '.verdict == "proved" and ([.promises[].verdict] == ["proved", "proved"])' "$proof_ok" || fail "conv_promises_proof: $(cat "$proof_ok")"
build_out proved_ok "$REL" "$P/promises:conv_promises_proved"
cmp "$proof_ok" "$proved_ok" || fail "conv_promises_proved differs from conv_promises_proof"

begin "prover verdict: violated"
build_out proof_limit "$REL" "$P/promises:red_wrong_limit_proof"
tool holds '.verdict == "violated" and .promises[0].verdict == "violated" and (.promises[0].given | type == "object") and (.promises[0].got | type == "object")' "$proof_limit" || fail "red_wrong_limit_proof: $(cat "$proof_limit")"
is_red "$REL" "$P/promises:red_wrong_limit_proved" "promise: FAILED: not proved"

build_out proof_writes "$REL" "$P/promises:red_writes_out_proof"
tool holds '.verdict == "violated" and .promises[0].verdict == "violated" and (.promises[0].given | type == "object") and (.promises[0].got | type == "object")' "$proof_writes" || fail "red_writes_out_proof: $(cat "$proof_writes")"
is_red "$REL" "$P/promises:red_writes_out_proved" "promise: FAILED: not proved"

begin "prover verdict: bounded"
build_out proof_bounded "$REL" "$P/promises:red_bounded_proof"
tool holds '.verdict == "bounded" and .promises[0].verdict == "bounded" and (.promises[0].property | contains(".unwind."))' "$proof_bounded" || fail "red_bounded_proof: $(cat "$proof_bounded")"
is_red "$REL" "$P/promises:red_bounded_proved" "promise: FAILED: not proved"

begin "prover verdict: vacuous"
build_out proof_vacuous "$REL" "$P/promises:red_never_requires_proof"
tool holds '.verdict == "vacuous" and .promises[0].verdict == "vacuous"' "$proof_vacuous" || fail "red_never_requires_proof: $(cat "$proof_vacuous")"
is_red "$REL" "$P/promises:red_never_requires_proved" "promise: FAILED: not proved"

begin "prover verdict: violated takes precedence over bounded"
build_out proof_both "$REL" "$P/promises:red_violated_and_bounded_proof"
tool holds '.verdict == "violated" and .promises[0].verdict == "violated"' "$proof_both" || fail "red_violated_and_bounded_proof: $(cat "$proof_both")"
is_red "$REL" "$P/promises:red_violated_and_bounded_proved" "promise: FAILED: not proved"

begin "compare mode: kept, weakened, undecided, new, removed, and purity"
build_out runner "$REL" "gate//promise:run"
run "$out/cmp_tools.log" build --target-platforms "$REL" toolchains//:llvm toolchains//:sysroot toolchains//:cbmc_tree --show-full-output || fail "compare toolchains do not build" "$out/cmp_tools.log"
llvm_dir="$(awk 'substr($1, length($1) - 16) == "toolchains//:llvm" { print $2 }' "$out/cmp_tools.log")"
sysroot_dir="$(awk 'substr($1, length($1) - 19) == "toolchains//:sysroot" { print $2 }' "$out/cmp_tools.log")"
clang_bin="$llvm_dir/bin/clang-19"
cbmc_bin="$(awk 'substr($1, length($1) - 21) == "toolchains//:cbmc_tree" { print $2 }' "$out/cmp_tools.log")/usr/bin/cbmc"
[ -x "$cbmc_bin" ] || fail "missing cbmc for compare" "$out/cmp_tools.log"
[ -x "$clang_bin" ] && [ -d "$sysroot_dir/usr/include" ] || fail "missing clang or sysroot for compare" "$out/cmp_tools.log"

mkdir -p "$out/cmp_i" "$out/cmp_out"
for src in selftest/promise/compare/*.c; do
  name="$(basename "$src" .c)"
  "$clang_bin" --sysroot="$sysroot_dir" -DCTEST_PROMISE_PROVE -E -std=c17 -I. "$src" -o "$out/cmp_i/$name.i" 2> "$out/cmp_pp.log" || fail "preprocess $src" "$out/cmp_pp.log"
done

cmp_check() {
  local label="$1" want_rc="$2" old="$3" new="$4" ou="$5" nu="$6" expr="$7"
  shift 7
  local rc=0
  "$runner" --compare "$out/cmp_i/$old.i" "$out/cmp_i/$new.i" --cbmc "$cbmc_bin" --cpp "$clang_bin" --sysroot "$sysroot_dir" --old-unwind "$ou" --new-unwind "$nu" "$@" --out "$out/cmp_out/$label.json" > "$out/cmp_out/$label.log" 2>&1 || rc=$?
  [ "$rc" -eq "$want_rc" ] || fail "compare $label: exit $rc (want $want_rc)" "$out/cmp_out/$label.log"
  if [ "$want_rc" -eq 2 ]; then
    [ ! -e "$out/cmp_out/$label.json" ] || fail "compare $label wrote result file on exit 2"
  else
    tool holds "$expr" "$out/cmp_out/$label.json" || fail "compare $label: $(cat "$out/cmp_out/$label.json")"
  fi
}

cmp_check same_words 0 base kept_same_words 8 8 '.schema == "promise-compare/1" and .verdict == "kept" and .promises[0].verdict == "kept"'
cmp_check stronger_ensures 0 base kept_stronger_ensures 8 8 '.verdict == "kept"'
cmp_check wider_requires 0 base kept_wider_requires 8 8 '.verdict == "kept"'
cmp_check larger_bound 0 base base 8 16 '.verdict == "kept" and .bounds.old_unwind == 8 and .bounds.new_unwind == 16'
cmp_check member_collision 0 member_collision base 8 8 '.verdict == "kept"'

cmp_check dropped_guarantee 1 base weak_dropped_guarantee 8 8 '.verdict == "weakened" and .promises[0].failed == "B" and (.promises[0].given | type == "object") and (.promises[0].got | type == "object")'
cmp_check loosened_guarantee 1 base weak_loosened_guarantee 8 8 '.verdict == "weakened" and .promises[0].failed == "B" and (.promises[0].given | type == "object") and (.promises[0].got | type == "object")'
cmp_check narrower_requires 1 base weak_narrower_requires 8 8 '.verdict == "weakened" and .promises[0].failed == "A" and (.promises[0].given | type == "object")'
cmp_check smaller_bound 1 base base 8 4 '.verdict == "weakened" and (.promises[0].reason | contains("smaller"))'
cmp_check smaller_bound_diff 1 base struct_gained_member 8 4 '.verdict == "weakened" and (.promises[0].reason | contains("smaller"))'
cmp_check helper_changed 1 helper_old helper_new 8 8 '.verdict == "weakened" and .promises[0].failed == "A" and (.promises[0].given | type == "object")'
cmp_check enum_changed 1 helper_old enum_changed 8 8 '.verdict == "weakened" and .promises[0].failed == "B" and (.promises[0].given | type == "object") and (.promises[0].got | type == "object")'
cmp_check static_const_changed 1 static_const_old static_const_new 8 8 '.verdict == "weakened" and .promises[0].failed == "A" and (.promises[0].given | type == "object")'

cmp_check struct_gained 1 base struct_gained_member 8 8 '.verdict == "undecided" and (.promises[0].reason | contains("given struct"))'
cmp_check struct_reordered 1 base struct_reordered 8 8 '.verdict == "undecided" and (.promises[0].reason | contains("given struct"))'
cmp_check loop_above 1 loop_above_bound loop_above_bound 4 4 '.verdict == "undecided" and (.promises[0].property | contains(".unwind."))'
cmp_check impure_file 1 base impure_file_static 8 8 '.verdict == "undecided" and (.promises[0].reason | contains("static data"))'
cmp_check impure_ptr 1 base impure_ptr_static 8 8 '.verdict == "undecided" and (.promises[0].reason | contains("static data"))'
cmp_check impure_local 1 base impure_local_static 8 8 '.verdict == "undecided" and (.promises[0].reason | contains("static data"))'

cmp_check multi 1 multi_old multi_new 8 8 '.verdict == "removed" and ([.promises[].name] == ["added_fn", "gone_fn", "keep_fn"]) and ([.promises[].verdict] == ["new", "removed", "kept"])'
cmp_check multi_added 0 multi_old multi_new 8 8 '.verdict == "new" and .promises[0].name == "added_fn"' --function added_fn
cmp_check multi_gone 1 multi_old multi_new 8 8 '.verdict == "removed" and .promises[0].name == "gone_fn"' --function gone_fn
cmp_check bad_fn 2 base base 8 8 'true' --function no_such_promise

begin "prover runner soundness checks"
mkdir -p "$out/sound_i" "$out/sound_out"
for src in selftest/promise/sound/prove_*.c selftest/promise/promises/conv_promises.c; do
  name="$(basename "$src" .c)"
  "$clang_bin" --sysroot="$sysroot_dir" -DCTEST_PROMISE_PROVE -E -std=c17 -I. "$src" -o "$out/sound_i/$name.i" 2> "$out/sound_pp.log" || fail "preprocess $src (prove)" "$out/sound_pp.log"
  "$clang_bin" --sysroot="$sysroot_dir" -E -std=c17 -I. "$src" -o "$out/sound_i/$name.test.i" 2> "$out/sound_pp.log" || fail "preprocess $src (test)" "$out/sound_pp.log"
done
for src in selftest/promise/sound/compare_*.c; do
  name="$(basename "$src" .c)"
  inc=""
  if [ "$name" = "compare_sys_old" ]; then
    inc="-Iselftest/promise/sound/inc/old"
  elif [ "$name" = "compare_sys_new" ]; then
    inc="-Iselftest/promise/sound/inc/new"
  fi
  "$clang_bin" --sysroot="$sysroot_dir" -DCTEST_PROMISE_PROVE -E -std=c17 -I. $inc "$src" -o "$out/sound_i/$name.i" 2> "$out/sound_pp.log" || fail "preprocess $src" "$out/sound_pp.log"
  "$clang_bin" --sysroot="$sysroot_dir" -E -std=c17 -I. $inc "$src" -o "$out/sound_i/$name.test.i" 2> "$out/sound_pp.log" || fail "preprocess $src (test)" "$out/sound_pp.log"
done
sed 's|selftest/promise/sound/inc/old/range_ok.h|inc/range_ok.h|g' "$out/sound_i/compare_sys_old.i" > "$out/sound_i/compare_sys_same_old.i"
sed 's|selftest/promise/sound/inc/new/range_ok.h|inc/range_ok.h|g' "$out/sound_i/compare_sys_new.i" > "$out/sound_i/compare_sys_same_new.i"
sed 's|# 1 "inc/range_ok.h" 1|# 1 "inc/range_ok.h" 1 3|' "$out/sound_i/compare_sys_same_old.i" | grep -v '^# 2 "inc/range_ok.h" 3$' > "$out/sound_i/compare_sys_ent3_old.i"
sed 's|# 1 "inc/range_ok.h" 1|# 1 "inc/range_ok.h" 1 3|' "$out/sound_i/compare_sys_same_new.i" | grep -v '^# 2 "inc/range_ok.h" 3$' > "$out/sound_i/compare_sys_ent3_new.i"

prove_check() {
  local label="$1" want_rc="$2" name="$3" unwind="$4" expect="$5"
  local rc=0
  "$runner" --cbmc "$cbmc_bin" --cpp "$clang_bin" --sysroot "$sysroot_dir" --input "$out/sound_i/$name.i" --test-input "$out/sound_i/$name.test.i" --unwind "$unwind" --out "$out/sound_out/$label.json" > "$out/sound_out/$label.log" 2>&1 || rc=$?
  [ "$rc" -eq "$want_rc" ] || fail "prove $label: exit $rc (want $want_rc)" "$out/sound_out/$label.log"
  if [ "$want_rc" -eq 2 ]; then
    [ ! -e "$out/sound_out/$label.json" ] || fail "prove $label wrote result file on exit 2"
    grep -qF -- "$expect" "$out/sound_out/$label.log" || fail "prove $label missing message: $expect" "$out/sound_out/$label.log"
  else
    tool holds "$expect" "$out/sound_out/$label.json" || fail "prove $label: $(cat "$out/sound_out/$label.json")"
  fi
}

cmp_sound_check() {
  local label="$1" want_rc="$2" old="$3" new="$4" expect="$5"
  local rc=0
  "$runner" --compare "$out/sound_i/$old.i" "$out/sound_i/$new.i" --cbmc "$cbmc_bin" --cpp "$clang_bin" --sysroot "$sysroot_dir" --old-unwind 4 --new-unwind 4 --out "$out/sound_out/$label.json" > "$out/sound_out/$label.log" 2>&1 || rc=$?
  [ "$rc" -eq "$want_rc" ] || fail "compare $label: exit $rc (want $want_rc)" "$out/sound_out/$label.log"
  if [ "$want_rc" -eq 2 ]; then
    [ ! -e "$out/sound_out/$label.json" ] || fail "compare $label wrote result file on exit 2"
    grep -qF -- "$expect" "$out/sound_out/$label.log" || fail "compare $label missing message: $expect" "$out/sound_out/$label.log"
  else
    tool holds "$expect" "$out/sound_out/$label.json" || fail "compare $label: $(cat "$out/sound_out/$label.json")"
  fi
}

cmp_test_check() { # cmp_test_check LABEL WANT_RC OLD NEW TEST EXPECT [--check-pair]
  local label="$1" want_rc="$2" old="$3" new="$4" test="$5" expect="$6" extra="${7-}"
  local rc=0
  "$runner" --compare "$out/sound_i/$old.i" "$out/sound_i/$new.i" --test-input "$out/sound_i/$test.test.i" $extra \
    --cbmc "$cbmc_bin" --cpp "$clang_bin" --sysroot "$sysroot_dir" --old-unwind 4 --new-unwind 4 --out "$out/sound_out/$label.json" \
    > "$out/sound_out/$label.log" 2>&1 || rc=$?
  [ "$rc" -eq "$want_rc" ] || fail "compare test $label: exit $rc (want $want_rc)" "$out/sound_out/$label.log"
  if [ "$want_rc" -eq 2 ]; then
    [ ! -e "$out/sound_out/$label.json" ] || fail "compare test $label wrote result file on exit 2"
    grep -qF -- "$expect" "$out/sound_out/$label.log" || fail "compare test $label missing message: $expect" "$out/sound_out/$label.log"
  else
    tool holds "$expect" "$out/sound_out/$label.json" || fail "compare test $label: $(cat "$out/sound_out/$label.json")"
  fi
}

prove_check conv_direct 0 conv_promises 4 '.verdict == "proved"'
prove_check control_violated 1 prove_control 4 '.verdict == "violated"'
prove_check macro_name_violated 1 prove_macro_name 4 '.verdict == "violated"'
prove_check refuses_prover_assertion_in_code 2 prove_assert_in_code 4 '__CPROVER_assert'
prove_check endless_loop_bounded 1 prove_endless_loop 4 '.verdict == "bounded" and (.promises[0].property | contains(".unwind."))'
prove_check trap_not_proved 1 prove_trap 4 '.verdict == "violated"'
prove_check refuse_unreachable 2 prove_unreachable 4 '__builtin_unreachable'
prove_check refuse_restrict 2 prove_restrict 4 'restrict is not allowed'

prove_check refuse_assume_code 2 prove_assume_code 4 'buggy_size_to_u16'
prove_check refuse_asm_label 2 prove_asm_label 4 'buggy_size_to_u16'
prove_check refuse_assume_wrapper 2 prove_assume_wrapper 4 'restrict_value'
prove_check refuse_assume_fp 2 prove_assume_fp 4 'buggy_size_to_u16_run'
prove_check refuse_abort 2 prove_abort 4 'abort'
prove_check refuse_exit 2 prove_exit 4 'exit'
prove_check refuse_exit_iso 2 prove_exit_iso 4 '_Exit'
prove_check refuse_longjmp 2 prove_longjmp 4 'longjmp'
prove_check refuse_ifdef 2 prove_ifdef 4 'differs with and without CTEST_PROMISE_PROVE'
prove_check refuse_header_macro 2 prove_header_macro 4 'differs with and without CTEST_PROMISE_PROVE'
prove_check refuse_forged_marker 2 prove_forged_marker 4 'differs with and without CTEST_PROMISE_PROVE'
prove_check refuse_own_macro 2 prove_own_macro 4 'reserved runner identifier'
prove_check refuse_reserved_cmp 2 prove_reserved_cmp 4 'reserved runner identifier'
prove_check refuse_define_before 2 prove_define_before 4 'no matching PROMISE expansion'

cmp_sound_check cmp_control_kept 0 compare_control compare_control '.verdict == "kept"'
cmp_sound_check cmp_control_weak 1 compare_control compare_control_weak '.verdict == "weakened"'
cmp_sound_check cmp_refuse_assume_ens 2 compare_control compare_assume_ens '_cg_new_range_fn_ensures'
cmp_sound_check cmp_refuse_assume_req 2 compare_control compare_assume_req '_cg_new_range_fn_requires'
cmp_sound_check cmp_refuse_assume_macro 2 compare_control compare_assume_macro '_cg_new_range_fn_ensures'
cmp_sound_check cmp_refuse_asm_label 2 compare_control compare_asm_label '_cg_new_range_fn_ensures'
cmp_sound_check cmp_refuse_unreachable 2 compare_control compare_unreachable '__builtin_unreachable'
cmp_sound_check cmp_abort_refused 2 compare_control compare_abort 'missing body for function _cg_new_abort'
cmp_sound_check cmp_sys_header_diff 1 compare_sys_old compare_sys_new '.verdict == "weakened"'
cmp_sound_check cmp_sys_same_path 1 compare_sys_same_old compare_sys_same_new '.verdict == "weakened"'
cmp_sound_check cmp_sys_ent3_diff 1 compare_sys_ent3_old compare_sys_ent3_new '.verdict == "weakened"'
cmp_sound_check cmp_bare_flag3 1 compare_bare_flag3_old compare_bare_flag3_new '.verdict == "weakened"'
cmp_test_check cmp_pair_ok 0 compare_control compare_control compare_control '.verdict == "kept"'
cmp_test_check refuse_test_ifdef 2 compare_control compare_ifdef compare_ifdef 'differs with and without CTEST_PROMISE_PROVE'
cmp_test_check refuse_test_header 2 compare_control compare_header_macro compare_header_macro 'differs with and without CTEST_PROMISE_PROVE'
cmp_test_check refuse_pair_ifdef 2 compare_control compare_ifdef compare_ifdef 'differs with and without CTEST_PROMISE_PROVE' --check-pair
cmp_test_check refuse_pair_header 2 compare_control compare_header_macro compare_header_macro 'differs with and without CTEST_PROMISE_PROVE' --check-pair

prove_check refuse_asm_value 2 prove_asm_value 4 'buggy_size_to_u16'
prove_check refuse_asm_empty 2 prove_asm_empty 4 'buggy_size_to_u16'
prove_check refuse_asm_file_scope 2 prove_asm_file_scope 4 'assembly construct'
prove_check refuse_object_size 2 prove_object_size 4 '__builtin_object_size'
prove_check refuse_sync_builtin 2 prove_sync_builtin 4 '__sync_synchronize'
prove_check refuse_atomic_builtin 2 prove_atomic_builtin 4 '__atomic_load_n'
prove_check refuse_c11_builtin 2 prove_c11_builtin 4 '__c11_atomic_load'
prove_check refuse_reserved_local 2 prove_reserved_local 4 '__custom_value'
prove_check refuse_pragma_bounds 2 prove_pragma_bounds 4 'disallowed pragma'
prove_check refuse_pragma_pack 2 prove_pragma_pack 4 'disallowed pragma'
prove_check refuse_pragma_op 2 prove_pragma_op 4 'disallowed pragma'
prove_check allow_pragma_stdc_clang 0 prove_pragma_allowed 4 '.verdict == "proved"'
prove_check refuse_attr_cleanup 2 prove_attr_cleanup 4 'disallowed attribute'
prove_check allow_attr_require 0 prove_attr_allowed 4 '.verdict == "proved"'
prove_check refuse_long_double 2 prove_long_double 4 'long double'

cmp_sound_check cmp_refuse_asm_empty 2 compare_control compare_asm_empty '_cg_new_range_fn_ensures'
cmp_sound_check cmp_refuse_object_size 2 compare_control compare_object_size '__builtin_object_size'
cmp_sound_check cmp_refuse_pragma_bounds 2 compare_control compare_pragma_bounds 'disallowed pragma'
cmp_sound_check cmp_refuse_attr_cleanup 2 compare_control compare_attr_cleanup 'disallowed attribute'
cmp_sound_check cmp_refuse_long_double 2 compare_control compare_long_double 'long double'

begin "library models and pinned preprocessor with empty PATH"
mkdir -p "$out/cpp_tmp" "$out/bad_cpp"
printf '#!/bin/sh\nexit 1\n' > "$out/bad_cpp/fail1"
printf '#!/bin/sh\nexit 0\n' > "$out/bad_cpp/noop"
chmod +x "$out/bad_cpp/fail1" "$out/bad_cpp/noop"

mem_check() {
  local label="$1" want_rc="$2" name="$3" cpp_arg="$4" expect="$5"
  local rc=0
  env -i PATH=/nonexistent TMPDIR="$out/cpp_tmp" "$runner" --cbmc "$cbmc_bin" --cpp "$cpp_arg" --sysroot "$sysroot_dir" --input "$out/sound_i/$name.i" --test-input "$out/sound_i/$name.test.i" --unwind 8 --out "$out/sound_out/$label.json" > "$out/sound_out/$label.log" 2>&1 || rc=$?
  [ "$rc" -eq "$want_rc" ] || fail "mem $label: exit $rc (want $want_rc)" "$out/sound_out/$label.log"
  if [ "$want_rc" -eq 2 ]; then
    [ ! -e "$out/sound_out/$label.json" ] || fail "mem $label wrote result file on exit 2"
    grep -qF -- "$expect" "$out/sound_out/$label.log" || fail "mem $label missing message: $expect" "$out/sound_out/$label.log"
  else
    tool holds "$expect" "$out/sound_out/$label.json" || fail "mem $label: $(cat "$out/sound_out/$label.json")"
  fi
}

mem_check mem_ok_empty_path 0 prove_mem_ok "$clang_bin" '.verdict == "proved"'
mem_check mem_bad_empty_path 1 prove_mem_bad "$clang_bin" '.verdict == "violated"'
mem_check mem_cpp_missing 2 prove_mem_ok "$out/bad_cpp/missing" 'preprocessor --cpp could not be run'
mem_check mem_cpp_exit1 2 prove_mem_ok "$out/bad_cpp/fail1" 'preprocessor --cpp failed'
mem_check mem_cpp_noop 2 prove_mem_ok "$out/bad_cpp/noop" 'preprocessor --cpp produced no output'
mkdir -p "$out/empty_sysroot"
pinned_sysroot="$sysroot_dir"
sysroot_dir="$out/empty_sysroot"
mem_check mem_empty_sysroot 2 prove_mem_ok "$clang_bin" 'preprocessor --cpp failed'
sysroot_dir="$pinned_sysroot"
leftover="$(find "$out/cpp_tmp" -maxdepth 1 -name 'promise_cpp_*')"
[ -z "$leftover" ] || fail "leftover preprocessor directory: $leftover"

echo "elapsed ${SECONDS}s"
echo "promise selftest: all $step steps passed"
