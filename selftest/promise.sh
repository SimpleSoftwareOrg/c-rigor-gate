#!/usr/bin/env bash
# Self-test of c_promise (#868, #878, docs/promise.md): the rule, the PROMISE macro, reference comparisons, and the BUCK file
# check on the fixtures of selftest/promise/promises and selftest/promise/utf8. Green promises pass for narrow_size_to_u16,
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
begin() { step=$((step + 1)); echo "[$step] $1"; }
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
write_given_promise() { # write_given_promise SOURCE GIVEN_JSON DEST: replace the _draw function with literals from GIVEN_JSON
  local source="$1" given="$2" dest="$3"
  jq -rn --rawfile src "$source" --argjson given "$given" '
    def c_literal($decl):
      . as $value
      | if ($value | type) == "number" then
          ($value | tostring)
          + (if $decl == "size_t" then "UL"
             elif $decl == "uint64_t" then "ULL"
             elif $decl == "int64_t" then "LL"
             elif ($decl == "uint8_t" or $decl == "uint16_t" or $decl == "uint32_t" or
                   $decl == "unsigned" or $decl == "unsigned int" or $decl == "unsigned short" or
                   $decl == "unsigned char") then "U"
             elif ($decl == "int8_t" or $decl == "int16_t" or $decl == "int32_t" or $decl == "int") then ""
             else error("unsupported given member type: " + $decl) end)
        elif ($value | type) == "boolean" then (if $value then "true" else "false" end)
        else error("unsupported given value: " + ($value | tojson)) end;
    $src as $text
    | ($text | capture("static void (?<name>[A-Za-z_][A-Za-z0-9_]*)_draw\\(ctest_draw_t \\*draw, struct (?<base>[A-Za-z_][A-Za-z0-9_]*)_given \\*given\\)")) as $sig
    | ($text | capture("struct " + $sig.base + "_given \\{(?<body>[^}]*)\\}")) as $st
    | ([$st.body | match("([A-Za-z_][A-Za-z0-9_ \\t\\r\\n]*?)[ \\t\\r\\n]+([A-Za-z_][A-Za-z0-9_]*)[ \\t\\r\\n]*;"; "g") | {type: (.captures[0].string | gsub("^\\s+|\\s+$"; "")), name: .captures[1].string}]) as $members
    | if ($members | map(.name) | sort) != ($given | keys | sort) then error("given members do not match the promise struct") else . end
    | ($text | index("static void " + $sig.name + "_draw(")) as $start
    | ($text[$start:] | index("}")) as $rel
    | ($start + $rel) as $close
    | ("static void " + $sig.name + "_draw(ctest_draw_t *draw, struct " + $sig.base + "_given *given) {\n"
       + "    (void)ctest_draw_below(draw, 1U);\n"
       + ([$members[] as $m | "    given->" + $m.name + " = " + ($given[$m.name] | c_literal($m.type)) + ";"] | join("\n"))
       + "\n}") as $draw
    | $text[0:$start] + $draw + $text[$close + 1:]
  ' > "$dest"
}

rm -rf "$scratch"
mkdir -p "$scratch/utf8"
cp -R selftest/promise/promises "$scratch/promises"
mkdir -p "$scratch/bodies"
cp selftest/promise/bodies/*.c "$scratch/bodies/"
cp selftest/promise/utf8/*.c selftest/promise/utf8/*.h "$scratch/utf8/"
cp selftest/promise/source/good.c "$scratch/module_good.c"
cp selftest/promise/source/red_change.c "$scratch/module_broken.c"
cp selftest/promise/source/core.c "$scratch/module_with_helper.c"
cp selftest/promise/flavour/value.c "$scratch/flavour_value.c"
sed '/^#ifdef/d; /^#else$/,/^#endif$/d' selftest/promise/flavour/value.c > "$scratch/flavour_plain.c"
cp selftest/promise/source/one_memory.c "$scratch/module_one_memory.c"
mkdir -p "$scratch/helper" "$scratch/promises"
cp selftest/promise/source/helper.c "$scratch/helper/helper.c"
cp selftest/promise/source/green_promises.c "$scratch/promises/source_promises.c"
cp selftest/promise/source/green_promises.c "$scratch/promises/source_helper_promises.c"
cp selftest/promise/source/green_promises.c "$scratch/promises/source_one_memory_promises.c"
cp selftest/promise/source/red_change_promises.c "$scratch/promises/source_red_promises.c"
cp selftest/promise/promises/red_never_requires.c "$scratch/promises/source_generated_promises.c"
cp selftest/promise/source/green_promises.c "$scratch/promises/flavour_value_promises.c"
cp selftest/promise/source/green_promises.c "$scratch/promises/flavour_plain_promises.c"
cp selftest/promise/flavour/value_promises.c "$scratch/promises/flavour_promise_promises.c"
printf '%s\n' 'int selftest_promise_self(void) {' '    return 0;' '}' > "$scratch/self.c"
printf '%s\n' 'load("@gate//rules:c.bzl", "c_enum", "c_library", "c_shared")' \
  'c_library(name = "self", srcs = ["self.c"], visibility = ["PUBLIC"])' \
  'c_library(name = "conv", srcs = ["bodies/narrow.c"], exported_deps = ["gate//rt:conv"], visibility = ["PUBLIC"])' \
  'c_library(name = "limit", srcs = ["bodies/limit.c"], exported_deps = ["gate//rt:conv"], visibility = ["PUBLIC"])' \
  'c_library(name = "writes_out", srcs = ["bodies/writes_out.c"], exported_deps = ["gate//rt:conv"], visibility = ["PUBLIC"])' \
  'c_library(name = "count_up", srcs = ["bodies/count_up.c"], visibility = ["PUBLIC"])' \
  'c_library(name = "sum_to", srcs = ["bodies/sum_to.c"], visibility = ["PUBLIC"])' \
  'c_library(name = "id_fn", srcs = ["bodies/id_fn.c"], visibility = ["PUBLIC"])' \
  'c_library(name = "utf8_count", srcs = ["utf8/utf8_count.c"], headers = ["utf8/utf8_count.h"], visibility = ["PUBLIC"])' \
  'c_library(name = "utf8_count_buggy", srcs = ["utf8/utf8_count_buggy.c"], headers = ["utf8/utf8_count_buggy.h"], visibility = ["PUBLIC"])' \
  'c_library(name = "module_good", srcs = ["module_good.c"], visibility = ["PUBLIC"])' \
  'c_library(name = "module_broken", srcs = ["module_broken.c"], visibility = ["PUBLIC"])' \
  'c_library(name = "module_one_memory", srcs = ["module_one_memory.c"], visibility = ["PUBLIC"])' \
  'c_library(name = "flavour_value", srcs = ["flavour_value.c"], visibility = ["PUBLIC"])' \
  'c_library(name = "flavour_plain", srcs = ["flavour_plain.c"], visibility = ["PUBLIC"])' \
  'c_shared(name = "flavour_file", deps = [":flavour_plain"], symbol = "module_value", max_bytes = 8192)' \
  'c_library(name = "module_with_helper", srcs = ["module_with_helper.c"], deps = ["//selftest/scratch_promise/helper:helper"], visibility = ["PUBLIC"])' \
  'c_enum(name = "gen_mode", symbol = "gen_mode", values = {"GEN_OFF": 0}, visibility = ["PUBLIC"])' > "$scratch/BUCK"
printf '%s\n' 'load("@gate//rules:c.bzl", "c_library")' \
  'c_library(name = "helper", srcs = ["helper.c"], visibility = ["PUBLIC"])' > "$scratch/helper/BUCK"
cat >> "$scratch/promises/BUCK" <<'B'

c_promise(
    name = "source_promises",
    srcs = ["source_promises.c"],
    deps = ["//selftest/scratch_promise:module_good"],
    prove = True,
    unwind = 8,
)

c_promise(
    name = "source_red",
    srcs = ["source_red_promises.c"],
    deps = ["//selftest/scratch_promise:module_broken"],
    prove = True,
    unwind = 8,
)

c_promise(
    name = "source_one_memory",
    srcs = ["source_one_memory_promises.c"],
    deps = ["//selftest/scratch_promise:module_one_memory"],
    prove = True,
    unwind = 8,
)

c_promise(
    name = "source_helper",
    srcs = ["source_helper_promises.c"],
    deps = ["//selftest/scratch_promise:module_with_helper"],
    prove = True,
    unwind = 8,
)

c_promise(
    name = "source_generated",
    srcs = ["source_generated_promises.c"],
    deps = ["//selftest/scratch_promise:gen_mode"],
    prove = True,
    unwind = 8,
)
B

for name in value plain promise; do
  module=flavour_$name
  [ "$name" != promise ] || module=flavour_plain
  cat >> "$scratch/promises/BUCK" <<B

c_promise(
    name = "flavour_$name",
    srcs = ["flavour_${name}_promises.c"],
    deps = ["//selftest/scratch_promise:$module"],
    prove = True,
    unwind = 8,
)
B
done

begin "green promises pass in release and san"
for plat in "$REL" "$SAN"; do
  build_out results "$plat" "$P/promises:conv_promises_results"
  tool passed "$results" conv_promises/narrow_size_to_u16 conv_promises/narrow_u64_to_u8 || fail "conv_promises in $plat: $(cat "$results")"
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
tool holds '.kind == "c_promise" and .promise.functions == ["narrow_size_to_u16", "narrow_u64_to_u8"] and .promise.module == "//selftest/scratch_promise:conv" and .promise.proved == true and .promise.unwind == 16 and .promise.sources == ["selftest/scratch_promise/promises/conv_promises.c"]' "$facts" || fail "facts promise: $(cat "$facts")"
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

begin "a violated proof input fails the property test and a keeping input passes"
limit_given="$(jq -c '.promises[0].given' "$proof_limit")" || fail "cannot read the given of red_wrong_limit"
write_given_promise selftest/promise/promises/red_wrong_limit.c "$limit_given" "$scratch/promises/replay_wrong_limit_bad.c" || fail "cannot write the wrong_limit replay copy"
write_given_promise selftest/promise/promises/red_wrong_limit.c '{"before":7,"value":1}' "$scratch/promises/replay_wrong_limit_good.c" || fail "cannot write the wrong_limit keeping copy"
writes_given="$(jq -c '.promises[0].given' "$proof_writes")" || fail "cannot read the given of red_writes_out"
write_given_promise selftest/promise/promises/red_writes_out.c "$writes_given" "$scratch/promises/replay_writes_out_bad.c" || fail "cannot write the writes_out replay copy"
write_given_promise selftest/promise/promises/red_writes_out.c '{"before":7,"value":1}' "$scratch/promises/replay_writes_out_good.c" || fail "cannot write the writes_out keeping copy"
for name in replay_wrong_limit_bad replay_wrong_limit_good replay_writes_out_bad replay_writes_out_good; do
  case "$name" in *wrong_limit*) body=limit ;; *) body=writes_out ;; esac
  printf '\nc_promise(\n    name = "%s",\n    srcs = ["%s.c"],\n    deps = ["//selftest/scratch_promise:%s"],\n)\n' "$name" "$name" "$body" >> "$scratch/promises/BUCK"
done

build_out replay_limit_bad "$REL" "$P/promises:replay_wrong_limit_bad_results"
tool tests '[.[]] | length == 1 and .[0].status == "fail" and (.[0].reason | contains("buggy_size_to_u16_ensures"))' "$replay_limit_bad" || fail "replay_wrong_limit_bad: $(cat "$replay_limit_bad")"
build_out replay_limit_good "$REL" "$P/promises:replay_wrong_limit_good_results"
tool tests '[.[]] | length == 1 and .[0].status == "pass"' "$replay_limit_good" || fail "replay_wrong_limit_good: $(cat "$replay_limit_good")"
build_out replay_writes_bad "$REL" "$P/promises:replay_writes_out_bad_results"
tool tests '[.[]] | length == 1 and .[0].status == "fail" and (.[0].reason | contains("buggy_u64_to_u8_ensures"))' "$replay_writes_bad" || fail "replay_writes_out_bad: $(cat "$replay_writes_bad")"
build_out replay_writes_good "$REL" "$P/promises:replay_writes_out_good_results"
tool tests '[.[]] | length == 1 and .[0].status == "pass"' "$replay_writes_good" || fail "replay_writes_out_good: $(cat "$replay_writes_good")"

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

begin "compare mode: kept, stronger, weakened, undecided, new, removed, and purity"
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

cmp_check same_words 0 base kept_same_words 8 8 '.schema == "promise-compare/1" and .verdict == "kept" and .promises[0].verdict == "kept" and .promises[0].stronger == false'
cmp_check stronger_ensures 0 base kept_stronger_ensures 8 8 '.verdict == "kept" and .promises[0].stronger == true'
cmp_check wider_requires 0 base kept_wider_requires 8 8 '.verdict == "kept" and .promises[0].stronger == true'
cmp_check second_undecided 0 base second_undecided 8 8 '.verdict == "kept" and .promises[0].verdict == "kept" and .promises[0].stronger == null'
cmp_check bounds_differ 0 base kept_same_words 8 16 '.verdict == "kept" and .promises[0].stronger == true'
cmp_check larger_bound 0 base base 8 16 '.verdict == "kept" and .bounds.old_unwind == 8 and .bounds.new_unwind == 16 and (.promises[0] | has("stronger") | not)'
cmp_check member_collision 0 member_collision base 8 8 '.verdict == "kept"'

cmp_check dropped_guarantee 1 base weak_dropped_guarantee 8 8 '.verdict == "weakened" and .promises[0].failed == "B" and (.promises[0].given | type == "object") and (.promises[0].got | type == "object")'
cmp_check loosened_guarantee 1 base weak_loosened_guarantee 8 8 '.verdict == "weakened" and .promises[0].failed == "B" and (.promises[0].given | type == "object") and (.promises[0].got | type == "object")'
cmp_check narrower_requires 1 base weak_narrower_requires 8 8 '.verdict == "weakened" and .promises[0].failed == "A" and (.promises[0].given | type == "object")'
cmp_check smaller_bound 1 base base 8 4 '.verdict == "weakened" and (.promises[0].reason | contains("smaller"))'
cmp_check smaller_bound_diff 1 base struct_gained_member 8 4 '.verdict == "weakened" and (.promises[0].reason | contains("smaller"))'
cmp_check helper_changed 1 helper_old helper_new 8 8 '.verdict == "weakened" and .promises[0].failed == "A" and (.promises[0].given | type == "object")'
cmp_check enum_changed 1 helper_old enum_changed 8 8 '.verdict == "weakened" and .promises[0].failed == "B" and (.promises[0].given | type == "object") and (.promises[0].got | type == "object")'
cmp_check static_const_changed 1 static_const_old static_const_new 8 8 '.verdict == "weakened" and .promises[0].failed == "A" and (.promises[0].given | type == "object")'

cmp_check run_changed 1 base weak_run 8 8 '.verdict == "weakened" and .promises[0].failed == "run" and (.promises[0].reason | contains("run"))'
cmp_check run_helper_changed 1 base weak_run_helper 8 8 '.verdict == "weakened" and .promises[0].failed == "run"'
cmp_check run_helper_body 1 weak_run_helper weak_run_helper_body 8 8 '.verdict == "weakened" and .promises[0].failed == "run"'
cmp_check draw_changed 1 base weak_draw 8 8 '.verdict == "weakened" and .promises[0].failed == "draw" and (.promises[0].reason | contains("draw"))'
cmp_check run_layout 0 base kept_run_layout 8 8 '.verdict == "kept"'
for inner in inner_enum inner_tag nameless; do
  cmp_check "$inner" 1 inner_old "weak_$inner" 8 8 '.verdict == "weakened" and .promises[0].failed == "run"'
done
cmp_check inner_layout 0 inner_old kept_inner_layout 8 8 '.verdict == "kept"'

cmp_check struct_gained 1 base struct_gained_member 8 8 '.verdict == "undecided" and (.promises[0].reason | contains("given struct"))'
cmp_check struct_reordered 1 base struct_reordered 8 8 '.verdict == "undecided" and (.promises[0].reason | contains("given struct"))'
cmp_check loop_above 1 loop_above_bound loop_above_bound 4 4 '.verdict == "undecided" and (.promises[0].property | contains(".unwind."))'
cmp_check impure_file 1 base impure_file_static 8 8 '.verdict == "undecided" and (.promises[0].reason | contains("static data"))'
cmp_check impure_ptr 1 base impure_ptr_static 8 8 '.verdict == "undecided" and (.promises[0].reason | contains("static data"))'
# What C leaves open is open in both predicates too, and unchanged words keep their promise.
for open_value in static_state text_size; do
  cmp_check "open_$open_value" 1 base "weak_$open_value" 8 8 '.verdict == "weakened" and .promises[0].failed == "B"'
done
cmp_check open_same_words 0 weak_static_state kept_static_state 8 8 '.verdict == "kept" and .promises[0].stronger == false'
# The words decide only when every declaration behind them is the same one, also one of a system header.
cmp_check header_type 1 header_type_old weak_header_type 8 8 '.verdict == "weakened" and .promises[0].failed == "B"'
cmp_check header_type_same 0 header_type_old kept_header_type 8 8 '.verdict == "kept" and .promises[0].stronger == false'
cmp_check header_run 1 header_run_old weak_header_run 8 8 '.verdict == "weakened" and .promises[0].failed == "run"'
# The structs of a promise are compared by their members, and that comparison sees no alignment.
cmp_check given_align 1 base weak_given_align 8 8 '.verdict == "weakened" and .promises[0].failed == "run"'
# The names of the two structs belong to them alone, so a comparison may leave them to the one by members.
for shared_name in given_function got_enum; do
  cmp_check "shared_$shared_name" 1 "${shared_name}_old" "${shared_name}_new" 8 8 '.verdict == "undecided" and (.promises[0].reason | contains("is kept for its two structs"))'
done
cmp_check near_name 0 kept_near_name kept_near_name 8 8 '.verdict == "kept"'
# A type that has the name of the promised function is no declaration of the function.
cmp_check promised_tag 1 promised_tag_old promised_tag_new 8 8 '.verdict == "weakened" and .promises[0].failed == "run"'
for atomic in "base refused_atomic" "refused_atomic base"; do
  cmp_check "atomic_${atomic%% *}" 1 ${atomic} 8 8 '.verdict == "undecided" and (.promises[0].reason | contains("_Atomic"))'
done
# A text with C that is not allowed has no verdict, on either side, also in a promise that is new or that nobody changed; so its repair needs the
# same yes as any other comparison without an answer.
changed_value='.promises[0].verdict == "undecided" and (.promises[0].reason | contains("the value of an assignment"))'
cmp_check change_member 1 base refused_change_member 8 8 "$changed_value"
cmp_check change_member_same 1 refused_change_member refused_change_member 8 8 "$changed_value"
cmp_check change_member_repair 1 refused_change_member kept_copy 8 8 "$changed_value"
cmp_check change_member_repaired 0 base kept_copy 8 8 '.verdict == "kept"'
cmp_check change_member_new 1 base refused_new_promise 8 8 '[.promises[] | [.name, .verdict]] == [["other_fn", "undecided"], ["range_fn", "removed"]]'
cmp_check number_bits 1 base refused_number_bits 8 8 '.promises[0].verdict == "undecided" and (.promises[0].reason | contains("a type that is not on the list"))'
for sides in "base refused_number_enum" "refused_number_enum base" "refused_number_enum refused_number_enum"; do
  cmp_check "number_enum_${sides// /_}" 1 ${sides} 8 8 '.promises[0].verdict == "undecided" and (.promises[0].reason | contains("a type that is not on the list"))'
done
for sides in "base refused_object_size" "refused_object_size base" "refused_object_size refused_object_size"; do
  cmp_check "object_size_${sides// /_}" 1 ${sides} 8 8 '.promises[0].verdict == "undecided" and (.promises[0].reason | contains("no constant expression in C"))'
done
for sides in "base own_answer" "own_answer base"; do
  cmp_check "own_answer_${sides%% *}" 2 ${sides} 8 8 'true'
  grep -qF 'ctest_value_0 belongs to the runner' "$out/cmp_out/own_answer_${sides%% *}.log" || fail "compare own_answer: another reason" "$out/cmp_out/own_answer_${sides%% *}.log"
done
for sides in "base refused_own_words" "refused_own_words base"; do
  cmp_check "own_words_${sides%% *}" 1 ${sides} 8 8 '.verdict == "undecided" and (.promises[0].reason | contains("from outside of the file of the promise"))'
done
for name in refused_words_requires refused_words_ensures; do
  for sides in "base $name" "$name base" "$name $name"; do
    cmp_check "words_${sides// /_}" 1 ${sides} 8 8 '.verdict == "undecided" and (.promises[0].reason | contains("changes something that lives on after it"))'
  done
done
# What a promise takes from a header is part of its text, so a change of the header counts.
for what in enum macro const body; do
  cmp_check "header_$what" 1 "header_${what}_old" "header_${what}_new" 8 8 '.verdict == "weakened" and .promises[0].failed == "A"'
done
# A helper with another name has another `__func__`; in code that no promise reaches it may stand.
cmp_check function_name 1 function_name_old function_name_new 8 8 '.verdict == "undecided" and (.promises[0].reason | contains("the name of the function as a text"))'
cmp_check function_name_apart 0 kept_function_name kept_function_name 8 8 '.verdict == "kept"'
# A refused text has no verdict, whatever its words say.
cmp_check refused_same_words 1 refused_static_state refused_static_state 8 8 '.verdict == "undecided" and (.promises[0].reason | contains("assigned from another assignment"))'
# No one can say what a function does that a pointer leads to.
cmp_check empty_entry 1 base weak_empty_entry 8 8 '.verdict == "undecided" and (.promises[0].reason | contains("changes something that lives on after it"))'
# A write of static data is found behind 300 functions, and a text that is too long for the check gets no answer.
long_path() { # long_path NAME COUNT: `requires` calls COUNT functions, and the last one writes
  awk -v count="$2" '
    /^static bool range_fn_requires/ {
      print "static bool check_0(uint32_t value) {\n    static uint32_t calls;\n    calls = value;\n    return calls < 200U;\n}"
      for (idx = 1; idx <= count; idx++) printf "static bool check_%d(uint32_t value) {\n    return check_%d(value);\n}\n", idx, idx - 1
    }
    /return given->value <= 100U;/ { printf "    return given->value <= 100U && check_%d(given->value);\n", count; next }
    { print }' selftest/promise/compare/base.c > "$out/$1.c"
  "$clang_bin" --sysroot="$sysroot_dir" -DCTEST_PROMISE_PROVE -E -std=c17 -I. "$out/$1.c" -o "$out/cmp_i/$1.i" || fail "cannot preprocess $1"
}
long_path impure_far 300
cmp_check impure_far 1 base impure_far 8 8 '.verdict == "undecided" and (.promises[0].reason | contains("static data"))'
long_path impure_too_far 4200
cmp_check impure_too_far 2 base impure_too_far 8 8 'true'
cmp_check impure_local 1 base impure_local_static 8 8 '.verdict == "undecided" and (.promises[0].reason | contains("static data"))'
# An object without a value in the words of a promise: undecided on either side, and when it does not change.
for pair in base:refused_jump refused_jump:base refused_jump:refused_jump; do
  cmp_check "no_value_${pair/:/_}" 1 "${pair%:*}" "${pair#*:}" 8 8 '.verdict == "undecided" and (.promises[0].reason | contains("jumps past a declaration"))'
done
for pair in base:refused_union_tail refused_union_tail:base refused_union_tail:refused_union_tail; do
  cmp_check "no_value_${pair/:/_}" 1 "${pair%:*}" "${pair#*:}" 8 8 '.verdict == "undecided" and (.promises[0].reason | contains("have no value"))'
done
cmp_check no_return 0 base no_return 8 8 '.verdict == "kept" and .promises[0].stronger == false'
for pair in base:no_return_reached no_return_reached:base no_return_reached:no_return_reached; do
  cmp_check "no_value_${pair/:/_}" 1 "${pair%:*}" "${pair#*:}" 8 8 '.verdict == "undecided" and .promises[0].property == "__gate_no_end.assertion.1"'
done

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
for side in old new; do # the same under the path of a header that is there
  sed "s|\"inc/range_ok.h\"|\"$sysroot_dir/usr/include/stdint.h\"|" "$out/sound_i/compare_sys_ent3_$side.i" > "$out/sound_i/compare_sys_real_$side.i"
done

for src in selftest/promise/bodies/*.c; do
  name="$(basename "$src" .c)"
  "$clang_bin" --sysroot="$sysroot_dir" -E -std=c17 -I. "$src" -o "$out/sound_i/body_$name.i" 2> "$out/sound_pp.log" || fail "preprocess $src" "$out/sound_pp.log"
done

prove_check() { # prove_check LABEL WANT_RC NAME UNWIND EXPECT [BODY...]: the bodies are module sources of selftest/promise/bodies
  local label="$1" want_rc="$2" name="$3" unwind="$4" expect="$5"
  local rc=0 body sources=()
  shift 5
  for body in "$@"; do
    sources+=(--source "$out/sound_i/body_$body.i" --source-path "/work/bodies/$body.c")
  done
  "$runner" --cbmc "$cbmc_bin" --cpp "$clang_bin" --sysroot "$sysroot_dir" --input "$out/sound_i/$name.i" --test-input "$out/sound_i/$name.test.i" --unwind "$unwind" --out "$out/sound_out/$label.json" ${sources[@]+"${sources[@]}"} > "$out/sound_out/$label.log" 2>&1 || rc=$?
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

prove_check conv_direct 0 conv_promises 4 '.verdict == "proved"' narrow
prove_check control_violated 1 prove_control 4 '.verdict == "violated"' limit
prove_check macro_name_violated 1 prove_macro_name 4 '.verdict == "violated"' limit_macro_name
prove_check refuses_prover_assertion_in_code 2 prove_assert_in_code 4 '__CPROVER_assert'
prove_check endless_loop_bounded 1 prove_endless_loop 4 '.verdict == "bounded" and (.promises[0].property | contains(".unwind."))' limit_endless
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
# A file of a product that calls itself a header of the system gets no verdict.
cmp_sound_check cmp_sys_header_diff 2 compare_sys_old compare_sys_new 'is no header of the system'
cmp_sound_check cmp_sys_same_path 2 compare_sys_same_old compare_sys_same_new 'is no header of the system'
cmp_sound_check cmp_sys_ent3_diff 2 compare_sys_ent3_old compare_sys_ent3_new 'is no header of the system'
cmp_sound_check cmp_sys_real_diff 1 compare_sys_real_old compare_sys_real_new '.verdict == "weakened"'
cmp_sound_check cmp_bare_flag3 2 compare_bare_flag3_old compare_bare_flag3_new 'is no header of the system'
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
prove_check refuse_atomic_size 1 prove_atomic_size 4 '.verdict == "refused" and (.refused.what | contains("_Atomic"))'
prove_check plain_size 0 prove_plain_size 4 '.verdict == "proved"'
prove_check refuse_c11_builtin 2 prove_c11_builtin 4 '__c11_atomic_thread_fence'
prove_check refuse_reserved_local 2 prove_reserved_local 4 '__custom_value'
prove_check refuse_pragma_bounds 2 prove_pragma_bounds 4 'disallowed pragma'
prove_check refuse_pragma_pack 2 prove_pragma_pack 4 'disallowed pragma'
prove_check refuse_pragma_op 2 prove_pragma_op 4 'disallowed pragma'
prove_check allow_pragma_clang 0 prove_pragma_allowed 4 '.verdict == "proved"'
prove_check refuse_pragma_stdc 2 prove_pragma_stdc 4 'disallowed pragma'
prove_check refuse_attr_cleanup 2 prove_attr_cleanup 4 'disallowed attribute'
prove_check allow_attr_require 0 prove_attr_allowed 4 '.verdict == "proved"'
prove_check refuse_long_double 2 prove_long_double 4 'long double'

cmp_sound_check cmp_refuse_asm_empty 2 compare_control compare_asm_empty '_cg_new_range_fn_ensures'
cmp_sound_check cmp_refuse_object_size 2 compare_control compare_object_size '__builtin_object_size'
cmp_sound_check cmp_refuse_pragma_bounds 2 compare_control compare_pragma_bounds 'disallowed pragma'
cmp_sound_check cmp_refuse_attr_cleanup 2 compare_control compare_attr_cleanup 'disallowed attribute'
cmp_sound_check cmp_refuse_long_double 2 compare_control compare_long_double 'long double'

begin "proof cost in instructions"
cost_plain="$out/sound_out/conv_cost_plain.json"
cost_with="$out/sound_out/conv_cost_with.json"
cost_file="$out/sound_out/conv_cost.json"
cost_rc=0
"$runner" --cbmc "$cbmc_bin" --cpp "$clang_bin" --sysroot "$sysroot_dir" --input "$out/sound_i/conv_promises.i" --test-input "$out/sound_i/conv_promises.test.i" --unwind 4 --source "$out/sound_i/body_narrow.i" --source-path /work/bodies/narrow.c --out "$cost_plain" > "$out/sound_out/conv_cost_plain.log" 2>&1 || cost_rc=$?
[ "$cost_rc" -eq 0 ] || fail "proof cost without --cost: exit $cost_rc" "$out/sound_out/conv_cost_plain.log"
tool holds '.verdict == "proved" and ([.promises[].name] == ["narrow_size_to_u16", "narrow_u64_to_u8"])' "$cost_plain" || fail "proof cost plain result: $(cat "$cost_plain")"
cost_rc=0
"$runner" --cbmc "$cbmc_bin" --cpp "$clang_bin" --sysroot "$sysroot_dir" --input "$out/sound_i/conv_promises.i" --test-input "$out/sound_i/conv_promises.test.i" --unwind 4 --source "$out/sound_i/body_narrow.i" --source-path /work/bodies/narrow.c --out "$cost_with" --cost "$cost_file" > "$out/sound_out/conv_cost_with.log" 2>&1 || cost_rc=$?
[ "$cost_rc" -eq 0 ] || fail "proof cost with --cost: exit $cost_rc" "$out/sound_out/conv_cost_with.log"
cmp "$cost_plain" "$cost_with" || fail "proof result differs with --cost"
tool holds 'keys == ["counter", "instructions", "schema"] and .schema == "promise-cost/1" and ((.counter == "perf_event_open" and (.instructions | type) == "number" and .instructions > 0) or (.counter == "unavailable" and .instructions == null))' "$cost_file" || fail "cost result: $(cat "$cost_file")"
echo "proof cost: $(jq -r 'if .instructions == null then "unavailable" else (.instructions | tostring) end' "$cost_file") instructions"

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

begin "module sources: green source, helper in second source, same-named statics, red change and state"
src_i="$out/source_i"
mkdir -p "$src_i"
for src in selftest/promise/source/*_promises.c; do
  name="$(basename "$src" .c)"
  "$clang_bin" --sysroot="$sysroot_dir" -DCTEST_PROMISE_PROVE -E -std=c17 -I. "$src" -o "$src_i/$name.i" 2> "$out/source_pp.log" || fail "preprocess $src (prove)" "$out/source_pp.log"
  "$clang_bin" --sysroot="$sysroot_dir" -E -std=c17 -I. "$src" -o "$src_i/$name.test.i" 2> "$out/source_pp.log" || fail "preprocess $src (test)" "$out/source_pp.log"
done
for src in selftest/promise/source/*.c; do
  case "$src" in *_promises.c) continue ;; esac
  name="$(basename "$src" .c)"
  "$clang_bin" --sysroot="$sysroot_dir" -E -std=c17 -I. "$src" -o "$src_i/$name.i" 2> "$out/source_pp.log" || fail "preprocess $src" "$out/source_pp.log"
done

module_run_cbmc() {
  local label="$1" cbmc_arg="$2" want_rc="$3" expr="$4" input="$5"
  shift 5
  local json="$out/module_$label.json" log="$out/module_$label.log" rc=0
  "$runner" --cbmc "$cbmc_arg" --cpp "$clang_bin" --sysroot "$sysroot_dir" --input "$src_i/$input.i" --test-input "$src_i/$input.test.i" --unwind 4 --out "$json" "$@" > "$log" 2>&1 || rc=$?
  [ "$rc" -eq "$want_rc" ] || fail "module $label: exit $rc (want $want_rc)" "$log"
  [ -e "$json" ] || fail "module $label wrote no result" "$log"
  tool holds "$expr" "$json" || fail "module $label: $(cat "$json")"
}

module_run() {
  module_run_cbmc "$1" "$cbmc_bin" "$2" "$3" "$4" "${@:5}"
}

module_exit2() {
  local label="$1" cbmc_arg="$2" expect="$3" input="$4"
  shift 4
  local json="$out/module_$label.json" log="$out/module_$label.log" rc=0
  "$runner" --cbmc "$cbmc_arg" --cpp "$clang_bin" --sysroot "$sysroot_dir" --input "$src_i/$input.i" --test-input "$src_i/$input.test.i" --unwind 4 --out "$json" "$@" > "$log" 2>&1 || rc=$?
  [ "$rc" -eq 2 ] || fail "refuse $label: exit $rc (want 2)" "$log"
  [ ! -e "$json" ] || fail "refuse $label wrote result file on exit 2"
  grep -qF -- "$expect" "$log" || fail "refuse $label missing reason: $expect" "$log"
}

solo_sum="$(sha256sum "$src_i/solo.i" | awk '{print $1}')"
module_run green_solo 0 ".verdict == \"proved\" and .schema == \"promise-proof/2\" and .sources == [{\"path\":\"/work/solo.c\",\"preprocessed_sha256\":\"$solo_sum\"}]" green_promises --source "$src_i/solo.i" --source-path /work/solo.c

core_sum="$(sha256sum "$src_i/core.i" | awk '{print $1}')"
helper_sum="$(sha256sum "$src_i/helper.i" | awk '{print $1}')"
module_run green_two 0 ".verdict == \"proved\" and .schema == \"promise-proof/2\" and .sources == [{\"path\":\"/work/core.c\",\"preprocessed_sha256\":\"$core_sum\"},{\"path\":\"/work/helper.c\",\"preprocessed_sha256\":\"$helper_sum\"}]" green_promises --source "$src_i/helper.i" --source-path /work/helper.c --source "$src_i/core.i" --source-path /work/core.c

module_run red_change 1 '.verdict == "violated" and .schema == "promise-proof/2" and .promises[0].verdict == "violated" and (.promises[0].given | type == "object") and (.promises[0].got | type == "object")' red_change_promises --source "$src_i/red_change.i" --source-path /work/red_change.c
module_run red_state 1 '.verdict == "violated" and .schema == "promise-proof/2" and .promises[0].verdict == "violated" and (.promises[0].given | type == "object") and (.promises[0].got | type == "object")' red_state_promises --source "$src_i/red_state.i" --source-path /work/red_state.c
module_exit2 missing_body "$cbmc_bin" 'missing body for function module_missing' missing_promises
prove_check no_source_schema 0 prove_mem_ok 8 '.schema == "promise-proof/2" and .sources == [] and .verdict == "proved"'

begin "a text that the prover and the compiler read differently is refused, and its neighbour is proved"
agree_i="$out/agree_i"
mkdir -p "$agree_i"
for src in selftest/promise/agree/*.c; do
  name="$(basename "$src" .c)"
  "$clang_bin" --sysroot="$sysroot_dir" -DCTEST_PROMISE_PROVE -E -std=c17 -I. "$src" -o "$agree_i/$name.i" 2> "$out/agree_pp.log" || fail "preprocess $src" "$out/agree_pp.log"
  "$clang_bin" --sysroot="$sysroot_dir" -E -std=c17 -I. "$src" -o "$agree_i/$name.test.i" 2> "$out/agree_pp.log" || fail "preprocess $src (test)" "$out/agree_pp.log"
done

agree_run() { # agree_run LABEL WANT_RC EXPR INPUT_BASE SOURCE [UNWIND]
  local label="$1" want_rc="$2" expr="$3" input="$4" source="$5" rc=0
  local json="$out/agree_$label.json" log="$out/agree_$label.log"
  "$runner" --cbmc "$cbmc_bin" --cpp "$clang_bin" --sysroot "$sysroot_dir" --input "$input.i" --test-input "$input.test.i" --unwind "${6:-4}" --out "$json" --source "$source" --source-path "/work/$label.c" > "$log" 2>&1 || rc=$?
  [ "$rc" -eq "$want_rc" ] || fail "agree $label: exit $rc (want $want_rc)" "$log"
  tool holds "$expr" "$json" || fail "agree $label: $(cat "$json")"
}

agree_green() { # agree_green NAME [UNWIND]
  agree_run "$1" 0 '.verdict == "proved" and (has("refused") | not)' "$src_i/green_promises" "$agree_i/$1.i" "${2:-4}"
}

agree_violated() { # agree_violated NAME [PROPERTY]
  agree_run "$1" 1 ".verdict == \"violated\" and .promises[0].property == \"${2:-ctest_prove_module_value.assertion.1}\"" "$src_i/green_promises" "$agree_i/$1.i"
}

agree_red() { # agree_red NAME LINE WORDS: refused, with the file, the line, what is wrong and what to write instead
  agree_run "$1" 1 ".verdict == \"refused\" and .promises == [] and (.refused | keys) == [\"file\", \"instead\", \"line\", \"what\"] and .refused.line == $2 and (.refused.file | endswith(\"$1.c\")) and (.refused.what | contains(\"$3\")) and (.refused.instead | length > 0)" \
    "$src_i/green_promises" "$agree_i/$1.i"
}

agree_stopped() { # agree_stopped NAME WORDS: an earlier check ends the run without an answer
  module_exit2 "$1" "$cbmc_bin" "$2" green_promises --source "$agree_i/$1.i" --source-path "/work/$1.c"
}

# What the flags of the release build say about the values of a program (rules/c.bzl).
release_flags=(-O2 -ftrivial-auto-var-init=zero -fstrict-flex-arrays=3 -fno-strict-aliasing -ffp-contract=off)

agree_machine() { # agree_machine NAME: the program of the release compiler gives what the proof says
  printf '#include <stdint.h>\nextern uint32_t module_value(uint32_t v);\nint main(void) {\n    for (uint32_t v = 0U; v <= 100U; v++) {\n        if (module_value(v) != v + 33U) {\n            return 1;\n        }\n    }\n    return 0;\n}\n' > "$out/agree_main.c"
  "$clang_bin" --sysroot="$sysroot_dir" -std=c17 "${release_flags[@]}" -fuse-ld=lld "selftest/promise/agree/$1.c" "$out/agree_main.c" -o "$out/agree_machine" > "$out/agree_machine.log" 2>&1 || fail "cannot build $1" "$out/agree_machine.log"
  "$out/agree_machine" || fail "the program of $1 gives another number than the proof"
}

agree_red red_generic 4 '_Generic'
agree_green green_generic
agree_red red_bit_field 3 'bit-field'
agree_green green_bit_field
agree_red red_sizeof 3 'sizeof of an expression'
agree_green green_sizeof
agree_red red_alignof 3 '_Alignof of an expression'
agree_green green_alignof
agree_red red_literal_prefix 3 'prefix'
agree_red red_character_prefix 3 'prefix'
agree_green green_literal_prefix
agree_red red_self_assignment 7 'may read the same struct'
agree_green green_self_assignment
agree_violated violated_self_assignment
agree_red red_order_argument 7 'order open'
agree_red red_order_static 9 'order open'
agree_red red_order_pointer 8 'order open'
agree_red red_order_operand 4 'order open'
agree_green green_order
agree_red red_enum 5 'an enum is used as a number'
agree_red red_enum_unary 5 'an enum is used as a number'
agree_red red_enum_compound 5 'an enum is used as a number'
agree_red red_enum_constant 2 'not an int'
agree_green green_enum
agree_red red_enum_wide 5 'an enum is used as a number'
agree_red red_enum_index 7 'an enum is used as a number'
agree_red red_enum_size 4 'an enum is used as a number'
agree_green green_enum_wide
agree_red red_const_member 6 'has a const member'
agree_red red_const_member_local 3 'has a const member'
agree_red red_lasting_literal 2 'a compound literal outside of every function'
agree_green green_const_member
agree_red red_literal_loop 5 'a compound literal whose address is kept'
agree_red red_literal_jump 6 'a compound literal whose address is kept'
agree_green green_literal_loop
agree_red red_escape 2 'an escape in a literal'
agree_red red_escape_prefix 3 'an escape in a literal'
agree_green green_escape
agree_red red_range 2 'three dots'
agree_red red_range_case 4 'three dots'
agree_green green_range
# A line marker makes no text a header, and a file of the product under it gets no verdict: only the words of the real header lose the checks, and a body
# in one is refused.
agree_stopped red_header_name 'is no header of the system'
agree_red red_header_body 4 'in a header of it'
agree_green green_header_text
for name in literal part; do
  agree_run "red_header_$name" 1 '.verdict == "refused" and (.refused.what | contains("an escape in a literal"))' "$src_i/green_promises" "$agree_i/red_header_$name.i"
done
# A pragma works on the text after it, so a piece of a header that leaves one behind is the text of the product.
module_exit2 header_pragma "$cbmc_bin" 'disallowed pragma' green_promises --source "$agree_i/red_header_pragma.i" --source-path /work/red_header_pragma.c
agree_green green_header_pragma
# A control character of a text comes back in the answer of the prover; the result file is JSON all the same.
printf '#include <stdint.h>\nuint32_t module_value(uint32_t v) {\n    const char *text = "\\x01\\x1f\\n";\n    return v + 32U + (uint32_t)text[0];\n}\n' > "$out/control_text.c"
"$clang_bin" --sysroot="$sysroot_dir" -std=c17 -E "$out/control_text.c" -o "$out/control_text.i" || fail "cannot preprocess control_text"
agree_run control_text 0 '.verdict == "proved"' "$src_i/green_promises" "$out/control_text.i"
for body in static inline header; do
  case "$body" in header) file=body.h ;; *) file="red_body_${body}_promises.c" ;; esac
  agree_run "red_body_$body" 1 ".verdict == \"refused\" and (.refused.file | endswith(\"$file\")) and (.refused.what | contains(\"has a body in the text of the promise\"))" "$agree_i/red_body_${body}_promises" "$src_i/good.i"
done
agree_run green_body 0 '.verdict == "proved"' "$agree_i/green_body_promises" "$src_i/good.i"
agree_red red_attribute 2 'attribute in double brackets'
agree_red red_library_length 5 'C library'
agree_red red_library_undeclared 4 'C library'
agree_red red_library_address 4 'C library'
agree_green green_library 40
agree_violated violated_compare_size
agree_violated violated_shared_text
agree_violated violated_shared_object
agree_green green_shared_object 8
agree_violated violated_place_after
agree_green green_places 40
agree_violated violated_compare_difference
agree_red red_float_step 4 'floating number'
agree_red red_no_prototype 4 'without the types of its parameters'
agree_red red_address_number 4 'a pointer becomes a number'
agree_red red_number_address 3 'a pointer becomes a number'
agree_red red_const_cast 4 'a pointer to const'
agree_red red_const_text 3 'a text in quotes'
agree_red red_const_search 5 'a pointer to const'
agree_green green_const 5
agree_red red_bool_copy 7 'used as another type'
agree_red red_bool_fill 6 'used as another type'
agree_red red_bool_pointer 5 'used as another type'
agree_red red_bool_passage 4 'used as another type'
agree_red red_bool_union 10 'two of its members'
agree_red red_pointer_bytes 6 'used as another type'
agree_green green_memory 5
agree_red red_gap_bytes 10 'a gap between members'
agree_red red_gap_compare 10 'a gap between members'
agree_green green_gap
agree_red red_member_walk 16 'the address of a member'
agree_violated violated_member_copy __gate_inside.assertion.1
agree_green green_member
agree_red red_array_parameter 2 'static in the brackets'
agree_red red_fixed_float 6 'a value that the program starts with'
agree_violated violated_empty_entry __gate_known.assertion.1
agree_violated violated_empty_member __gate_known.assertion.1
agree_green green_entry
agree_violated violated_align_type
agree_red red_two_alignments 4 'two _Alignas for one name'
agree_green green_align_type
agree_violated violated_overlap_copy __gate_apart.assertion.1
agree_red red_copy_chain 7 'assigned from another assignment'
agree_green green_struct_copy
agree_violated violated_odd_distance __gate_distance.assertion.3
agree_violated violated_null_member __gate_held.assertion.1
# A part of an object needs the whole object: one behind the last has an address, and no member.
agree_violated violated_past_member __gate_held.assertion.1
agree_violated violated_past_row __gate_element.assertion.1
agree_green green_past_member
# A list that gives one place two values is read in two ways.
agree_red red_union_twice 6 'gives one place two values'
agree_red red_union_twice_place 10 'gives one place two values'
agree_red red_union_twice_index 6 'gives one place two values'
agree_red red_union_twice_tag 19 'gives one place two values'
agree_green green_union_twice
agree_green green_union_names
# A value without a name after one with a name, and a value inside braces that are left out, may go to another place.
agree_red red_value_after_name 11 'goes on without a name'
agree_red red_value_after_index 8 'goes on without a name'
agree_green green_value_after_name
agree_red red_no_braces 14 'leaves out the braces'
agree_red red_one_choice 3 'a union with one member'
agree_green green_braces
# A constant that the prover works out by itself, wherever it stands: no floating number in it, and the number of the compiler.
agree_red red_number_enum 2 'a floating number in a constant'
agree_red red_number_struct 3 'a floating number in a constant'
agree_red red_number_union 4 'a floating number in a constant'
agree_red red_number_result 2 'a floating number in a constant'
agree_red red_number_derived 2 'a floating number in a constant'
agree_red red_number_size 2 'a floating number in a constant'
agree_red red_number_member 2 'a floating number in a constant'
agree_red red_number_typedef 2 'a floating number in a constant'
agree_red red_number_align 2 'a floating number in a constant'
agree_red red_number_local 3 'a floating number in a constant'
agree_red red_number_index 2 'a floating number in a constant'
agree_red red_number_label 4 'works out and does not show'
agree_red red_number_name 3 'a floating number in the size of an array'
agree_red red_number_hidden 3 'with its parts inside of an expression'
agree_red red_number_open 3 'works out and does not show'
module_run other_number 1 '.verdict == "refused" and .refused.line == 2 and (.refused.file | endswith("other_number_size.c")) and (.refused.what | contains("a floating number in a constant"))' green_promises --source "$agree_i/other_number.i" --source-path /work/other_number.c --source "$agree_i/other_number_size.i" --source-path /work/other_number_size.c
agree_green green_computed_numbers
agree_machine green_computed_numbers
agree_red red_struct_behind 3 'works out and does not show'
# An object is no part of a constant expression, but its size is.
agree_red red_object_size 3 'no constant expression in C'
agree_stopped red_object_index 'expected constant expression'
agree_red red_object_local 4 'no constant expression in C'
agree_red red_object_parameter 2 'no constant expression in C'
agree_stopped red_object_enum 'enum is not a constant'
agree_stopped red_object_label 'expected constant expression'
agree_green green_measured_object
agree_machine green_measured_object
# A product has no names and no files of the runner, and none of its own files is a header of the system.
agree_stopped own_answer 'ctest_value_0 belongs to the runner'
agree_stopped own_answer_offset 'ctest_offset_0 belongs to the runner'
agree_stopped own_last_line 'ctest_text_end belongs to the runner'
agree_stopped own_file '__gate_promise_harness.c belongs to the runner'
agree_stopped own_file_escape 'a line marker has a file name with an escape'
agree_stopped own_header 'own_header.h is no header of the system'
# A compiler that answers 128 where it means 64 stands for two tools with two numbers, and one that leaves the questions out for a cut answer.
sed_bin="$(command -v sed)"
mkdir -p "$out/other_tree/bin"
ln -s "${clang_bin%/bin/*}/lib" "$out/other_tree/lib"
other_compiler() { # other_compiler EDIT
  cat > "$out/other_tree/bin/clang" <<EOF
#!/bin/sh
"$clang_bin" "\$@" > "$out/other_tree/answer" || exit
exec "$sed_bin" '$1' "$out/other_tree/answer"
EOF
  chmod +x "$out/other_tree/bin/clang"
}
other_compiler 's/"value": "64"/"value": "128"/'
clang_bin="$out/other_tree/bin/clang" agree_green number_none
for number in enum size index label small_label align struct member; do
  agree_green "number_$number"
  clang_bin="$out/other_tree/bin/clang" agree_stopped "number_$number" 'no verdict for module_value: prover failed to inspect goto functions'
done
# No answer, one at another place, and one that is left over.
for change in '/ctest_value_/,$d' 's/^    "offset": /&1/' '/ctest_value_/h;${x;/./{x;p;b;};x;}'; do
  other_compiler "$change"
  clang_bin="$out/other_tree/bin/clang" agree_stopped number_none 'the compiler did not answer exactly the questions about the numbers'
done
# Sizes, alignments and the bytes behind the first member of a union.
agree_red red_uneven_union 5 'another alignment than the compiler'
agree_green green_even_union
agree_red red_lost_alignment 5 'the prover leaves it out'
agree_red red_lost_alignment_record 5 'the prover leaves it out'
agree_red red_lost_alignment_nameless 5 'the prover leaves it out'
agree_green green_alignment
# The bytes behind a member of a union that a list of values does not fill have no value, wherever the list stands.
for place in tail:7 assign:8 zero:8 start:7 argument:10 return:7 struct:12 row:7 choice:8 place:7 part:11; do
  agree_red "red_union_${place%:*}" "${place#*:}" 'the bytes behind that member have no value'
done
# A jump past a declaration: the variable has no value either.
for place in switch:5 later:7 loop:8 goto:4 back:14; do
  agree_red "red_jump_${place%:*}" "${place#*:}" 'jumps past a declaration'
done
# The end of a function that gives no value is never reached, and the prover leaves a variable without a first value open.
agree_violated violated_no_return __gate_no_end.assertion.1
agree_violated violated_second_turn
agree_violated violated_member_left
agree_violated violated_text_tail
# What C leaves out of a list is zero, and a member that is stored leaves the other bytes of a union.
for name in green_union_start green_left_out green_union_store green_jump green_no_return; do
  agree_green "$name" 5
  agree_machine "$name"
done
# The name of a function, a date and a time: no one wrote these texts, and the prover may have another one than the library.
agree_red red_function_name 3 'the name of the function as a text'
agree_red red_function_name_size 3 'the name of the function as a text'
agree_red red_function_name_place 4 'the name of the function as a text'
agree_red red_build_time 2 'a date or a time'
agree_red red_build_date 3 'a date or a time'
agree_green green_made_texts
agree_green green_distance
agree_red red_complex 5 'a type that the gate does not know'
agree_green green_rows
agree_green green_static_place
agree_green green_text_read
# Only the C of docs/promise.md, "The C that a proof may hold", stands in a proof. What looks unusual and is allowed gives the same numbers in the
# program of the release compiler.
agree_red red_change_argument 11 'the value of an assignment'
agree_red red_change_bool 5 'the value of an assignment'
agree_red red_change_member 8 'the value of an assignment'
agree_red red_change_pointer 5 'the value of an assignment'
agree_red red_change_through_pointer 5 'the value of an assignment'
agree_red red_change_value 4 'the value of an assignment'
agree_red red_choice_pointer 5 '?: with parts'
agree_red red_comma 4 'the comma operator outside'
agree_red red_floating_argument 4 'a type that is not on the list'
agree_red red_floating_divide 10 'a type that is not on the list'
agree_red red_floating_hex 3 'a conversion that is not on the list'
agree_red red_floating_literal 3 'a conversion that is not on the list'
agree_red red_floating_member 7 'a type that is not on the list'
agree_red red_floating_name 4 'a type that is not on the list'
agree_red red_floating_quiet 11 'a type that is not on the list'
agree_red red_floating_result 4 'not compared between the prover'
agree_red red_floating_signalling 11 'a type that is not on the list'
agree_red red_floating_size 3 'a type that is not on the list'
agree_red red_floating_small 11 'a type that is not on the list'
agree_red red_floating_sum 6 'a type that is not on the list'
agree_red red_floating_table 4 'a type that is not on the list'
agree_red red_label_address 3 'an attribute or a word of a declaration'
agree_red red_noreturn 2 'an attribute or a word of a declaration'
agree_red red_offset_index 7 'a construct of C that is not on the list'
agree_red red_offset_local 12 'a construct of C that is not on the list'
agree_red red_offset_size 8 'a construct of C that is not on the list'
agree_red red_register 3 'an attribute or a word of a declaration'
agree_red red_statement_value 3 'a construct of C that is not on the list'
agree_red red_step_value_twice 5 'leaves their order open'
agree_red red_struct_choice_change 8 'the value of an assignment'
agree_red red_struct_choice_member 8 '?: with parts'
agree_red red_struct_choice_nested 8 '?: with parts'
agree_red red_struct_value_member 10 'a part is taken out of a struct'
agree_stopped red_wide_integer 'disallowed reserved identifier: __int128'
agree_stopped red_bit_integer 'disallowed reserved identifier: _BitInt'
agree_stopped red_change_volatile 'volatile is not allowed in a source'
agree_violated violated_step_wrap module_value.overflow.1
for name in green_step_value green_choice_struct green_offset; do
  agree_green "$name"
  agree_machine "$name"
done
printf 'uint32_t module_value(uint32_t v) {\n    return v + 33U\n}\n' > "$out/no_c.i"
module_exit2 no_c "$cbmc_bin" 'syntax error' green_promises --source "$out/no_c.i" --source-path /work/no_c.c
# The prover reads this one, and the compiler does not.
printf 'static more = 33;\nunsigned int module_value(unsigned int v) {\n    return v + (unsigned int)more;\n}\n' > "$out/no_c17.i"
module_exit2 no_c17 "$cbmc_bin" 'the compiler cannot read' green_promises --source "$out/no_c17.i" --source-path /work/no_c17.c
# The words of a promise stand on its own file: with a function or an object of the module, the module would judge itself.
for name in function:22 object:17 behind:7 tentative:17; do
  agree_run "red_own_${name%:*}" 1 ".verdict == \"refused\" and .promises == [] and .refused.line == ${name#*:} and (.refused.what | contains(\"from outside of the file of the promise\"))" \
    "$agree_i/red_own_${name%:*}_promises" "$agree_i/own_source.i"
done
# They change nothing but what is theirs: no parameter's memory, no static data, no volatile, and no helper does it for them.
for name in parameter:13 alias:13 helper:16 library:13 static:13 inner_static:16 volatile:12 got:15 given:15; do
  agree_run "red_words_${name%:*}" 1 ".verdict == \"refused\" and .promises == [] and .refused.line == ${name#*:} and (.refused.what | contains(\"changes something that lives on after it\"))" \
    "$agree_i/red_words_${name%:*}_promises" "$src_i/good.i"
done
agree_run green_words 0 '.verdict == "proved"' "$agree_i/green_words_promises" "$src_i/good.i"
agree_run green_own_words 0 '.verdict == "proved"' "$agree_i/green_own_words_promises" "$src_i/good.i"
# A long table is read by the prover, entry by entry: 12,000 right ones are proved, and one wrong one is found.
big_table() { # big_table NAME WRONG_INDEX
  awk -v wrong="$2" 'BEGIN {
    print "#include <stdint.h>"; print "static const uint8_t g_steps[] = {"
    for (idx = 0; idx < 12000; idx++) printf "%s%s", (idx == wrong ? "34U" : "33U"), (idx % 20 == 19 ? ",\n" : ", ")
    print "};"; print "uint32_t module_value(uint32_t v) {"; print "    return v + g_steps[v % 12000U];"; print "}"
  }' > "$out/$1.c"
  "$clang_bin" --sysroot="$sysroot_dir" -std=c17 -O2 -E "$out/$1.c" -o "$out/$1.i" || fail "cannot preprocess $1"
}
big_table table_right 12000
agree_run table_right 0 '.verdict == "proved"' "$src_i/green_promises" "$out/table_right.i"
big_table table_wrong 37
agree_run table_wrong 1 '.verdict == "violated" and .promises[0].property == "ctest_prove_module_value.assertion.1"' "$src_i/green_promises" "$out/table_wrong.i"
agree_green green_long_chain
for name in const end block; do
  module_run "red_link_$name" 1 '.verdict == "refused" and .promises == [] and .refused.line == '"$([ "$name" = block ] && echo 3 || echo 2)"' and (.refused.what | contains("two files declare this name"))' green_promises \
    --source "$agree_i/link_step.i" --source-path /work/link_step.c --source "$agree_i/red_link_$name.i" --source-path "/work/red_link_$name.c"
done
for name in green_link green_link_block; do
  module_run "$name" 0 '.verdict == "proved"' green_promises \
    --source "$agree_i/link_step.i" --source-path /work/link_step.c --source "$agree_i/$name.i" --source-path "/work/$name.c"
done

begin "the prover allows what the machine computes with each library function of the table"
release_flags=(-O2 -ftrivial-auto-var-init=zero -fstrict-flex-arrays=3 -fno-strict-aliasing -ffp-contract=off)
library=selftest/promise/library

library_machine() { # library_machine NAME FLAG: what each probe returns on this machine, one value a line
  local count idx
  count=$(grep -c '^int64_t probe_' "$library/$1.c")
  [ "$count" -ge 2 ] || fail "$library/$1.c has fewer than two probes"
  {
    echo '#include <stdint.h>'
    echo '#include <stdio.h>'
    for ((idx = 1; idx <= count; idx++)); do echo "int64_t probe_$idx(int32_t five);"; done
    echo 'int main(void) {'
    for ((idx = 1; idx <= count; idx++)); do echo "printf(\"%lld\\n\", (long long)probe_$idx(5));"; done
    echo 'return 0; }'
  } > "$out/machine.c"
  "$clang_bin" --sysroot="$sysroot_dir" -std=c17 "${release_flags[@]}" "$2" -c "$library/$1.c" -o "$out/probe.o" > "$out/library.log" 2>&1 &&
    "$clang_bin" --sysroot="$sysroot_dir" -fuse-ld=lld "$out/machine.c" "$out/probe.o" -o "$out/machine" -lm >> "$out/library.log" 2>&1 ||
    fail "cannot build the probes of $1" "$out/library.log"
  "$out/machine" > "$out/machine.txt" || fail "the probes of $1 do not run"
  [ "$(wc -l < "$out/machine.txt")" -eq "$count" ] || fail "the probes of $1 give no $count values"
}

library_allows() { # library_allows NAME: the prover finds a run in which every probe returns the value of the machine
  local idx=0 value
  {
    echo '#include "ctest/promise.h"'
    echo '#include <stdint.h>'
    echo 'struct library_given { int32_t five; };'
    echo 'struct library_got { bool same; };'
    while read -r value; do
      idx=$((idx + 1))
      echo "extern int64_t probe_$idx(int32_t five);"
    done < "$out/machine.txt"
    echo 'static bool library_requires(const struct library_given *given) { return given->five == 5; }'
    echo 'static bool library_ensures(const struct library_given *given, const struct library_got *got) { (void)given; return !got->same; }'
    echo 'static void library_run(const struct library_given *given, struct library_got *got) {'
    echo 'got->same = true;'
    idx=0
    while read -r value; do
      idx=$((idx + 1))
      case "$value" in -9223372036854775808) value=INT64_MIN ;; *) value="INT64_C($value)" ;; esac
      echo "if (probe_$idx(given->five) != $value) { got->same = false; }"
    done < "$out/machine.txt"
    echo '}'
    echo 'static void library_draw(ctest_draw_t *draw, struct library_given *given) { (void)draw; given->five = 5; }'
    echo 'PROMISE(library)'
    echo 'CTEST_SUITE("library", { "library", t_library })'
  } > "$out/library.c"
  local expand=("$clang_bin" --sysroot="$sysroot_dir" -std=c17 "${release_flags[@]}" -I. -E)
  "${expand[@]}" -DCTEST_PROMISE_PROVE "$out/library.c" -o "$out/library.i" && "${expand[@]}" "$out/library.c" -o "$out/library.test.i" &&
    "${expand[@]}" "$library/$1.c" -o "$out/library_probe.i" || fail "preprocess the probes of $1"
  agree_run "library_$1" 1 '.verdict == "violated" and .promises[0].property == "ctest_prove_library.assertion.1"' "$out/library" "$out/library_probe.i" 18
}

mapfile -t library_names < <(grep -o '{"[a-z_]*", LIBRARY_' promise/library_rules.c | cut -d '"' -f 2)
[ "${#library_names[@]}" -ge 20 ] || fail "promise/library_rules.c holds only ${#library_names[@]} functions this test can read"
[ "${#library_names[@]}" -eq "$(ls "$library"/*.c | wc -l)" ] || fail "$library holds other functions than promise/library_rules.c"
for name in "${library_names[@]}"; do
  [ -f "$library/$name.c" ] || fail "no probes for $name of promise/library_rules.c"
  grep -qE "(^|[^a-zA-Z_])$name\(" "$library/$name.c" || fail "$library/$name.c does not call $name"
  for mode in -fbuiltin -fno-builtin; do
    library_machine "$name" "$mode"
    library_allows "$name"
  done
done
library_machine strlen -fbuiltin
sed 's/^/1/' "$out/machine.txt" > "$out/machine_wrong.txt"
mv "$out/machine_wrong.txt" "$out/machine.txt" # the check itself: a value that the machine does not compute is not allowed
if (fail() { exit 9; }; library_allows strlen) 2> /dev/null; then fail "a wrong value of strlen counts as allowed"; fi

begin "module source proofs and refusals from two definition forms"
module_exit2 d_paren "$cbmc_bin" 'external definition of module_value appears twice' green_promises --source "$src_i/paren_ok.i" --source-path /work/paren_ok.c --source "$src_i/plain_bad.i" --source-path /work/plain_bad.c
module_exit2 d_knr "$cbmc_bin" 'external definition of module_value appears twice' green_promises --source "$src_i/knr2.i" --source-path /work/knr2.c --source "$src_i/plain_bad.i" --source-path /work/plain_bad.c
module_exit2 d_td "$cbmc_bin" 'external definition of module_value appears twice' green_promises --source "$src_i/td_ok.i" --source-path /work/td_ok.c --source "$src_i/plain_bad.i" --source-path /work/plain_bad.c
module_exit2 line_place "$cbmc_bin" 'external definition of module_value appears twice' green_promises --source "$src_i/good.i" --source-path /work/good.c --source "$src_i/line_place.i" --source-path /work/line_place.c
module_exit2 line_model "$cbmc_bin" 'defines memcpy' green_promises --source "$src_i/good.i" --source-path /work/good.c --source "$src_i/line_model.i" --source-path /work/line_model.c
mkdir -p "$out/no_name_one" "$out/no_name_two"
cp "$src_i/good.i" "$out/no_name_one/.i"
cp "$src_i/plain_bad.i" "$out/no_name_two/.i"
module_exit2 no_name "$cbmc_bin" 'external definition of module_value appears twice' green_promises --source "$out/no_name_one/.i" --source-path /work/good.c --source "$out/no_name_two/.i" --source-path /work/plain_bad.c
module_run honest 0 '.verdict == "proved" and .promises[0].verdict == "proved"' green_promises --source "$src_i/good.i" --source-path /work/good.c --source "$src_i/tname.i" --source-path /work/tname.c --source "$src_i/tname2.i" --source-path /work/tname2.c
module_run local_static2 1 '.verdict == "violated" and .promises[0].verdict == "violated"' green_promises --source "$src_i/local_static2.i" --source-path /work/local_static2.c
module_run global_other 1 '.verdict == "violated" and .promises[0].verdict == "violated"' green_promises --source "$src_i/global_other.i" --source-path /work/global_other.c
module_run extern_two 1 '.verdict == "violated" and .promises[0].verdict == "violated"' green_promises --source "$src_i/extern_state.i" --source-path /work/extern_state.c --source "$src_i/extern_def.i" --source-path /work/extern_def.c
module_run loops 1 '.verdict == "bounded" and .promises[0].verdict == "bounded" and (.promises[0].property | contains(".unwind."))' green_promises --source "$src_i/loops.i" --source-path /work/loops.c
module_run recurse 1 '.verdict == "violated" and .promises[0].verdict == "violated"' green_promises --source "$src_i/recurse.i" --source-path /work/recurse.c
module_run uninit 1 '.verdict == "violated" and .promises[0].verdict == "violated"' green_promises --source "$src_i/uninit.i" --source-path /work/uninit.c
module_run trap 1 '.verdict == "violated" and .promises[0].given.value == 50' green_promises --source "$src_i/trap.i" --source-path /work/trap.c
module_exit2 aborts "$cbmc_bin" 'the prover cannot follow abort, called by module_value: a path that ends there would count as kept' green_promises --source "$src_i/aborts.i" --source-path /work/aborts.c
module_exit2 alloc "$cbmc_bin" 'the prover cannot follow malloc, called by module_value: a path that ends there would count as kept' green_promises --source "$src_i/alloc.i" --source-path /work/alloc.c

begin "module source refusals: duplicates, symbols, guards, paths, limits"
module_exit2 dup_function "$cbmc_bin" 'external definition of duplicate_name appears twice' green_promises --source "$src_i/dup_a.i" --source-path /work/dup_a.c --source "$src_i/dup_b.i" --source-path /work/dup_b.c
module_exit2 dup_object "$cbmc_bin" 'external definition of duplicate_object appears twice' green_promises --source "$src_i/dup_obj_a.i" --source-path /work/dup_obj_a.c --source "$src_i/dup_obj_b.i" --source-path /work/dup_obj_b.c
module_exit2 dup_promise "$cbmc_bin" 'external definition of duplicate_promise_name appears twice' dup_promise_promises --source "$src_i/dup_promise_source.i" --source-path /work/dup_promise_source.c

module_exit2 weak "$cbmc_bin" 'source selftest/promise/source/weak.c:1: weak is not allowed in a source' green_promises --source "$src_i/weak.i" --source-path /work/weak.c
module_exit2 alias "$cbmc_bin" 'source selftest/promise/source/alias.c:1: alias is not allowed in a source' green_promises --source "$src_i/alias.i" --source-path /work/alias.c
module_exit2 ifunc "$cbmc_bin" 'source selftest/promise/source/ifunc.c:1: ifunc is not allowed in a source' green_promises --source "$src_i/ifunc.i" --source-path /work/ifunc.c
module_exit2 pragma_weak "$cbmc_bin" 'source selftest/promise/source/pragma_weak.c:1: weak is not allowed in a source' green_promises --source "$src_i/pragma_weak.i" --source-path /work/pragma_weak.c

module_exit2 main "$cbmc_bin" 'source selftest/promise/source/main.c:1: defines main' green_promises --source "$src_i/main.i" --source-path /work/main.c
module_exit2 ctest_name "$cbmc_bin" 'source selftest/promise/source/ctest_name.c:1: defines ctest_promised_name' green_promises --source "$src_i/ctest_name.i" --source-path /work/ctest_name.c
module_exit2 cprover_name "$cbmc_bin" 'source selftest/promise/source/cprover_name.c:1: disallowed built-in identifier: __CPROVER_helper' green_promises --source "$src_i/cprover_name.i" --source-path /work/cprover_name.c
module_exit2 model_memcpy "$cbmc_bin" 'source selftest/promise/source/model_memcpy.c:1: defines memcpy' green_promises --source "$src_i/model_memcpy.i" --source-path /work/model_memcpy.c

module_exit2 pragma_bad "$cbmc_bin" 'selftest/promise/source/pragma_bad.c:1: disallowed pragma' green_promises --source "$src_i/pragma_bad.i" --source-path /work/pragma_bad.c
module_exit2 pragma_op "$cbmc_bin" 'selftest/promise/source/pragma_op.c:1: disallowed pragma' green_promises --source "$src_i/pragma_op.i" --source-path /work/pragma_op.c
module_exit2 attr_bad "$cbmc_bin" 'selftest/promise/source/attr_bad.c:6: disallowed attribute: cleanup' green_promises --source "$src_i/attr_bad.i" --source-path /work/attr_bad.c
module_exit2 asm "$cbmc_bin" 'selftest/promise/source/asm_src.c:2: assembly construct is not allowed' green_promises --source "$src_i/asm_src.i" --source-path /work/asm_src.c
module_exit2 assume "$cbmc_bin" 'source selftest/promise/source/assume_src.c:2: disallowed built-in identifier: __CPROVER_assume' green_promises --source "$src_i/assume_src.i" --source-path /work/assume_src.c
module_exit2 unreachable "$cbmc_bin" 'source selftest/promise/source/builtin_unreach.c:2: disallowed built-in identifier: __builtin_unreachable' green_promises --source "$src_i/builtin_unreach.i" --source-path /work/builtin_unreach.c
module_exit2 reserved "$cbmc_bin" 'source selftest/promise/source/reserved_src.c:2: disallowed reserved identifier: __custom_value' green_promises --source "$src_i/reserved_src.i" --source-path /work/reserved_src.c
module_exit2 restrict "$cbmc_bin" 'source selftest/promise/source/restrict_src.c:1: restrict is not allowed in a source' green_promises --source "$src_i/restrict_src.i" --source-path /work/restrict_src.c
module_exit2 long_double "$cbmc_bin" 'source selftest/promise/source/long_double_src.c:1: long double is not allowed in a source' green_promises --source "$src_i/long_double_src.i" --source-path /work/long_double_src.c
module_exit2 volatile "$cbmc_bin" 'selftest/promise/source/volatile_src.c:1: volatile is not allowed in a source' green_promises --source "$src_i/volatile_src.i" --source-path /work/volatile_src.c
module_exit2 atomic "$cbmc_bin" 'selftest/promise/source/atomic_src.c:1: _Atomic is not allowed in a source' green_promises --source "$src_i/atomic_src.i" --source-path /work/atomic_src.c
module_exit2 thread_local "$cbmc_bin" 'selftest/promise/source/thread_local_src.c:1: _Thread_local is not allowed in a source' green_promises --source "$src_i/thread_local_src.i" --source-path /work/thread_local_src.c

module_exit2 path_relative "$cbmc_bin" 'source path is not absolute: work/solo.c' green_promises --source "$src_i/solo.i" --source-path work/solo.c
module_exit2 path_parent "$cbmc_bin" 'source path contains ..: /work/../solo.c' green_promises --source "$src_i/solo.i" --source-path /work/../solo.c
module_exit2 path_empty "$cbmc_bin" 'source path is empty' green_promises --source "$src_i/solo.i" --source-path ''
module_exit2 path_twice_shown "$cbmc_bin" 'source path appears twice: /work/solo.c' green_promises --source "$src_i/solo.i" --source-path /work/solo.c --source "$src_i/core.i" --source-path /work/solo.c
module_exit2 path_twice_file "$cbmc_bin" 'source path appears twice' green_promises --source "$src_i/solo.i" --source-path /work/solo_a.c --source "$src_i/solo.i" --source-path /work/solo_b.c
many_args=()
for idx in {1..65}; do
  many_args+=(--source "/nonexistent/source_$idx.i" --source-path "/work/source_$idx.c")
done
module_exit2 too_many "$cbmc_bin" 'too many source files' green_promises "${many_args[@]}"
truncate -s 67108865 "$out/big_source.i"
module_exit2 too_large "$cbmc_bin" 'source files exceed 64 MiB together' green_promises --source "$out/big_source.i" --source-path /work/big_source.c

begin "c_promise proves module sources: green, broken, helper library and generated source"
build_out source_green "$REL" "$P/promises:source_promises_proof"
tool holds '.verdict == "proved" and .schema == "promise-proof/2" and ([.sources[].path] == ["/selftest/scratch_promise/module_good.c"])' "$source_green" || fail "source_promises_proof: $(cat "$source_green")"
build_out source_green_proved "$REL" "$P/promises:source_promises_proved"
cmp "$source_green" "$source_green_proved" || fail "source_promises_proved differs from source_promises_proof"

build_out source_red "$REL" "$P/promises:source_red_proof"
tool holds '.verdict == "violated" and .promises[0].verdict == "violated" and (.promises[0].given | type == "object") and (.promises[0].got | type == "object")' "$source_red" || fail "source_red_proof: $(cat "$source_red")"
is_red "$REL" "$P/promises:source_red_proved" "promise: FAILED: not proved"

build_out source_helper "$REL" "$P/promises:source_helper_proof"
tool holds '.verdict == "proved" and ([.sources[].path] == ["/selftest/scratch_promise/helper/helper.c", "/selftest/scratch_promise/module_with_helper.c"])' "$source_helper" || fail "source_helper_proof: $(cat "$source_helper")"

build_out one_memory "$REL" "$P/promises:source_one_memory_proof"
tool holds '.verdict == "proved"' "$one_memory" || fail "source_one_memory_proof: $(cat "$one_memory")"
for plat in "$REL" "$SAN"; do
  build_out one_memory "$plat" "$P/promises:source_one_memory_results"
  tool tests '[.[]] | length == 1 and .[0].status == "pass"' "$one_memory" || fail "the library in $plat does not read memory as the proof does: $(cat "$one_memory")"
done

printf '%s\n' 'const char *build_day(void);' 'const char *build_day(void) { return __DATE__; }' > "$scratch/build_day.c"
printf '%s\n' 'c_library(name = "build_day", srcs = ["build_day.c"])' >> "$scratch/BUCK"
is_red "$REL" "$P:build_day" "-Wdate-time"

is_red "$REL" "$P/promises:source_generated_proof" "no verdict" "generated source" "//selftest/scratch_promise:gen_mode"

begin "a source that is another program in a shared object: refused in a proof, undecided in a comparison and for its callers"
flavour_texts() { # flavour_texts TARGET...: copy the texts that a grade reads to $out/flavour, below prove, test and source
  local log="$out/build.log" target
  for target; do
    run "$log" build --target-platforms "$REL" "$P/promises:$target[texts]" || fail "$target has no texts" "$log"
    cp -R "${flavour%/*/*}/__${target}__/graded/." "$out/flavour" || fail "no texts of $target" "$log"
  done
}
flavour_refused() { # flavour_refused NAME FILE LINE
  build_out flavour "$REL" "$P/promises:flavour_$1_proof"
  tool holds --arg file "$2" --argjson line "$3" '.verdict == "refused" and (.refused.file | endswith($file)) and .refused.line == $line and (.refused.what | contains("shared object")) and (.refused.instead | contains("__PIE__"))' "$flavour" ||
    fail "flavour_$1: $(cat "$flavour")"
  is_red "$REL" "$P/promises:flavour_$1_proved" "promise: FAILED: not proved"
}
flavour_run() { # flavour_run NAME CODE FILTER WORD...: the runner on texts of the build
  local name="$1" want="$2" filter="$3" rc=0; shift 3
  "$runner" "$@" --cbmc "$cbmc_bin" --cpp "$clang_bin" --sysroot "$sysroot_dir" --out "$out/flavour/$name.json" > "$out/flavour/$name.log" 2>&1 || rc=$?
  [ "$rc" = "$want" ] || fail "$name: exit $rc (want $want)" "$out/flavour/$name.log"
  tool holds "$filter" "$out/flavour/$name.json" || fail "$name: $(cat "$out/flavour/$name.json")"
}
build_out flavour "$REL" "$P:flavour_file"
build_out flavour "$REL" "$P/promises:flavour_plain_proved"
flavour_refused value "$scratch/flavour_value.c" 4
flavour_refused promise "$scratch/promises/flavour_promise_promises.c" 22
mkdir -p "$out/flavour"
flavour_texts flavour_value_proof flavour_plain_promise flavour_plain_proof flavour_promise_promise
proves="$out/flavour/prove/$scratch/promises" tests="$out/flavour/test/$scratch/promises" sources="$out/flavour/source/$scratch"
flavour_run compare_kept 0 '.verdict == "kept"' --compare "$proves/flavour_plain_promises.c.i" "$proves/flavour_plain_promises.c.i" \
  --test-input "$tests/flavour_plain_promises.c.i" --old-unwind 8 --new-unwind 8
flavour_run compare_new 1 '.verdict == "undecided" and (.promises[0].reason | contains("flavour_promise_promises.c:22: "))' \
  --compare "$proves/flavour_plain_promises.c.i" "$proves/flavour_promise_promises.c.i" --test-input "$tests/flavour_promise_promises.c.i" --old-unwind 8 --new-unwind 8
flavour_run compare_old 1 '.verdict == "undecided" and (.promises[0].reason | contains("flavour_promise_promises.c:22: "))' \
  --compare "$proves/flavour_promise_promises.c.i" "$proves/flavour_plain_promises.c.i" --test-input "$tests/flavour_plain_promises.c.i" --old-unwind 8 --new-unwind 8
calls='[.callers[] | [.caller, .calls[0].word, .calls[0].reason]]'
flavour_run callers_plain 0 "$calls"' == [["module_use", "shown", null]]' --callers --every-caller --promise-here "$proves/flavour_plain_promises.c.i" \
  --source "$sources/flavour_plain.c.i" --source-path /flavour_plain.c --unwind 8
flavour_run callers_source 1 "$calls"' == [["module_use", "undecided", "construct"]]' --callers --every-caller --promise-here "$proves/flavour_plain_promises.c.i" \
  --source "$sources/flavour_value.c.i" --source-path /flavour_value.c --unwind 8
grep -qF "$scratch/flavour_value.c:4: " "$out/flavour/callers_source.log" || fail "the check of the callers does not name the place" "$out/flavour/callers_source.log"
flavour_run callers_promise 1 "$calls"' == [["module_use", "undecided", "construct"]]' --callers --every-caller --promise-here "$proves/flavour_promise_promises.c.i" \
  --source "$sources/flavour_plain.c.i" --source-path /flavour_plain.c --unwind 8

begin "every text that a proof or a grade reads comes from the whole command of the objects that the build links"
tools/buck2 aquery --target-platforms "$REL" \
  "deps($P:flavour_file) + deps($P/promises:flavour_plain) + deps($P/promises:source_helper) + deps($P/promises:flavour_plain_proof) + deps($P/promises:source_helper_proof) + deps(\"$P/promises:flavour_plain_proof[texts]\") + deps(\"$P/promises:flavour_plain_promise[texts]\") + deps(\"$P/promises:source_helper_promise[texts]\") + deps(\"$P/promises:source_helper_proof[texts]\")" \
  --output-attribute '^(cmd|category|identifier)$' --json > "$out/same.json" 2> "$out/same.log" || fail "aquery failed" "$out/same.log"
same_kinds='{"promise_preprocess": 2, "promise_preprocess_test": 2, "promise_source_preprocess": 3, "promise_graded_text": 7}'
same_commands() { # same_commands FILTER: what differs when FILTER has changed the actions
  jq "$1" "$out/same.json" > "$out/same_now.json" || fail "cannot read the actions"
  jq -c --argjson modules "[\"$scratch/flavour_plain.c\"]" --argjson kinds "$same_kinds" -f selftest/same_commands.jq "$out/same_now.json" || fail "cannot compare the commands"
}
[ "$(same_commands .)" = '[]' ] || fail "the commands differ: $(same_commands .)"
for filter in 'map_values(if .identifier == "flavour_plain.c (pic)" then .cmd |= sub(", -c, "; ", -DONE_MORE, -c, ") else . end)' \
  'map_values(if .identifier == "flavour_plain.c" and .category == "c_compile" then .cmd |= sub(", -nostdinc, "; ", ") else . end)' \
  'map_values(if .category == "promise_source_preprocess" then .cmd |= sub(", -fPIC;, "; ", , ") else . end)' \
  'map_values(if .category == "promise_graded_text" then .cmd |= sub(", @flavour@, "; ", @flavour@, -DONE_MORE, ") else . end)' \
  'with_entries(select(.value.category != "promise_source_preprocess"))' \
  'map_values(if .category == "promise_source_preprocess" then .cmd |= sub("(?s)^.*, preprocess\\.sh, [^,]*, [^,]*, (?<words>.*)\\]$"; "[\(.words), -E, -o, x.i]") else . end)' \
  'with_entries(if .value.category == "promise_proof" then .value = {category: "another", identifier: "", cmd: "[clang, -E, -o, x.i, -c, x.c]"} else . end)' '{}'; do
  case "$(same_commands "$filter")" in '["'*) ;; *) fail "a difference between the commands is not seen: $filter" ;; esac
done

begin "a comparison takes no text that may be another one in the release build"
bash selftest/promise_readings.sh "$clang_bin" "$sysroot_dir" "$runner" "$cbmc_bin" > "$out/readings.log" 2>&1 || fail "the readings of a comparison" "$out/readings.log"

begin "compare mode refuses --source"
cmp_src_rc=0
"$runner" --compare "$out/sound_i/compare_control.i" "$out/sound_i/compare_control.i" --cbmc "$cbmc_bin" --cpp "$clang_bin" --sysroot "$sysroot_dir" --old-unwind 4 --new-unwind 4 --out "$out/module_compare_source.json" --source "$src_i/solo.i" --source-path /work/solo.c > "$out/module_compare_source.log" 2>&1 || cmp_src_rc=$?
[ "$cmp_src_rc" -eq 2 ] || fail "compare with --source: exit $cmp_src_rc (want 2)" "$out/module_compare_source.log"
[ ! -e "$out/module_compare_source.json" ] || fail "compare with --source wrote result file"
grep -qF -- 'compare mode does not accept --source' "$out/module_compare_source.log" || fail "compare with --source missing reason" "$out/module_compare_source.log"

begin "runner call shape, nondet-static, no-body property and prover warnings"
# The end of a parse tree, as the prover prints it: the name in the last line of the text, which has to hold the hash of the text before it.
head_bin="$(command -v head)"
tail_bin="$(command -v tail)"
sum_bin="$(command -v sha256sum)"
cat > "$out/tree_end" <<EOF
#!/bin/sh
sum="\$("$head_bin" -n -2 "\$1" | "$head_bin" -c -1 | "$sum_bin")"
line="\$("$tail_bin" -n 1 "\$1")"
name="ctest_text_end_\${sum%% *}"
[ "\$line" = "extern const char \$name[1];" ] || exit 1
printf '  * base_name: %s\n' "\$name"
EOF
chmod +x "$out/tree_end"
cat > "$out/fake_prove" <<EOF
#!/bin/sh
mode=""
fn=""
prev=""
has_nondet=0
for arg in "\$@"; do
  case "\$arg" in
    --show-symbol-table) mode=symbols ;;
    --show-goto-functions) mode=goto ;;
    --show-parse-tree) mode=parse ;;
    --function) mode=proof ;;
    --nondet-static) has_nondet=1 ;;
  esac
  if [ "\$prev" = "--function" ]; then fn="\$arg"; fi
  prev="\$arg"
done
printf 'CALL %s %s' "\$mode" "\$fn" >> "$out/fake_prove_calls.log"
for arg in "\$@"; do printf ' <%s>' "\$arg" >> "$out/fake_prove_calls.log"; done
if [ "\$mode" = parse ]; then read -r first < "\$arg"; printf ' %s' "\$first" >> "$out/fake_prove_calls.log"; fi
printf '\n' >> "$out/fake_prove_calls.log"
if [ "\$mode" = symbols ]; then printf '[{"symbolTable":{}}]\n'; exit 0; fi
if [ "\$mode" = goto ]; then printf '[{"functions":[{"name":"%s","isInternal":true,"isBodyAvailable":true,"instructions":[]}]}]\n' "\$fn"; exit 0; fi
if [ "\$mode" = parse ]; then exec "$out/tree_end" "\$arg"; fi
if [ "\$has_nondet" -ne 1 ]; then printf 'proof without --nondet-static\n' >&2; exit 7; fi
case "\$fn" in
  ctest_prove_*) printf '[{"cProverStatus":"success","result":[]}]\n'; exit 0 ;;
  ctest_meets_*) printf '[{"cProverStatus":"failure","result":[{"property":"%s.assertion.1","status":"FAILURE"}]}]\n' "\$fn"; exit 10 ;;
esac
exit 1
EOF
chmod +x "$out/fake_prove"
: > "$out/fake_prove_calls.log"
module_run_cbmc fake_sources "$out/fake_prove" 0 '.verdict == "proved" and .sources == [{"path":"/work/core.c","preprocessed_sha256":"'"$core_sum"'"},{"path":"/work/helper.c","preprocessed_sha256":"'"$helper_sum"'"}]' green_promises --source "$src_i/helper.i" --source-path /work/helper.c --source "$src_i/core.i" --source-path /work/core.c
[ -s "$out/fake_prove_calls.log" ] || fail "fake prover logged no call"
combined_symbols=0
core_symbols=0
helper_symbols=0
core_parse=0
helper_parse=0
promise_parse=0
while IFS= read -r call_line; do
  case "$call_line" in
    "CALL proof "*|"CALL goto "*)
      case "$call_line" in *"$src_i/core.i"*) ;; *) fail "call without first source: $call_line" ;; esac
      case "$call_line" in *"$src_i/helper.i"*) ;; *) fail "call without second source: $call_line" ;; esac ;;
    "CALL symbols "*)
      case "$call_line" in
        *"$src_i/core.i"*"$src_i/helper.i"*|*"$src_i/helper.i"*"$src_i/core.i"*) combined_symbols=$((combined_symbols + 1)) ;;
        *"$src_i/core.i"*) core_symbols=$((core_symbols + 1)) ;;
        *"$src_i/helper.i"*) helper_symbols=$((helper_symbols + 1)) ;;
      esac ;;
    "CALL parse "*)
      case "$call_line" in
        *".i>"*".i>"*) fail "parse call with two files: $call_line" ;;
        *source/core.c*) core_parse=$((core_parse + 1)) ;;
        *source/helper.c*) helper_parse=$((helper_parse + 1)) ;;
        *) promise_parse=$((promise_parse + 1)) ;;
      esac ;;
    *) fail "unexpected prover call: $call_line" ;;
  esac
done < "$out/fake_prove_calls.log"
[ "$combined_symbols" -eq 1 ] || fail "no combined symbol call with both sources"
[ "$core_symbols" -eq 1 ] && [ "$helper_symbols" -eq 1 ] || fail "symbol calls are not one per file"
[ "$core_parse" -eq 2 ] && [ "$helper_parse" -eq 2 ] && [ "$promise_parse" -eq 2 ] || fail "parse calls are not one file each"
module_run_cbmc fake_nondet_no_source "$out/fake_prove" 0 '.verdict == "proved" and .sources == []' green_promises

# Every call of the prover needs its whole answer: the n-th one gives nothing, half of it or other words, and says that all is well.
wc_bin="$(command -v wc)"
cat > "$out/short_prove" <<EOF
#!/bin/sh
read -r count < "$out/short_count"
count=\$((count + 1))
printf '%s\n' "\$count" > "$out/short_count"
read -r number action < "$out/short_plan"
if [ "\$count" -eq "\$number" ]; then
  case "\$action" in
    other) printf '[]\n' ;;
    half)
      "$cbmc_bin" "\$@" > "$out/short_whole"
      "$head_bin" -c "\$((\$("$wc_bin" -c < "$out/short_whole") / 2))" "$out/short_whole" ;;
  esac
  exit 0
fi
exec "$cbmc_bin" "\$@"
EOF
chmod +x "$out/short_prove"
short_run() { # short_run NUMBER ACTION
  printf '0\n' > "$out/short_count"
  printf '%s %s\n' "$1" "$2" > "$out/short_plan"
}
short_run 0 none
module_run_cbmc short_none "$out/short_prove" 0 '.verdict == "proved"' green_promises --source "$src_i/good.i" --source-path /work/good.c
read -r short_calls < "$out/short_count"
[ "$short_calls" -ge 7 ] || fail "a proof calls the prover only $short_calls times"
for ((number = 1; number <= short_calls; number++)); do
  for action in empty half other; do
    short_run "$number" "$action"
    module_exit2 "short_${number}_$action" "$out/short_prove" 'no verdict' green_promises --source "$src_i/good.i" --source-path /work/good.c
  done
done

cat > "$out/fake_no_body" <<EOF
#!/bin/sh
mode=""
fn=""
prev=""
for arg in "\$@"; do
  case "\$arg" in
    --show-symbol-table) mode=symbols ;;
    --show-goto-functions) mode=goto ;;
    --show-parse-tree) mode=parse ;;
    --function) mode=proof ;;
  esac
  if [ "\$prev" = "--function" ]; then fn="\$arg"; fi
  prev="\$arg"
done
if [ "\$mode" = symbols ]; then printf '[{"symbolTable":{}}]\n'; exit 0; fi
if [ "\$mode" = goto ]; then printf '[{"functions":[{"name":"%s","isInternal":true,"isBodyAvailable":true,"instructions":[]}]}]\n' "\$fn"; exit 0; fi
if [ "\$mode" = parse ]; then exec "$out/tree_end" "\$arg"; fi
printf '[{"cProverStatus":"failure","result":[{"property":"ctest_prove_module_missing.no-body.module_missing","status":"FAILURE"}]}]\n'
exit 10
EOF
chmod +x "$out/fake_no_body"
module_exit2 no_body_property "$out/fake_no_body" 'missing body for function module_missing' missing_promises

cat > "$out/fake_warn_json" <<EOF
#!/bin/sh
mode=""
for arg in "\$@"; do
  case "\$arg" in
    --show-symbol-table) mode=symbols ;;
    --show-parse-tree) mode=parse ;;
  esac
done
if [ "\$mode" = symbols ]; then printf '[{"messageType":"WARNING","messageText":"Ignoring definition of helper"},{"symbolTable":{}}]\n'; exit 0; fi
exit 1
EOF
chmod +x "$out/fake_warn_json"
module_exit2 warning_json "$out/fake_warn_json" 'Ignoring definition of helper' green_promises

cat > "$out/fake_warn_stderr" <<EOF
#!/bin/sh
mode=""
for arg in "\$@"; do
  case "\$arg" in
    --show-symbol-table) mode=symbols ;;
  esac
done
if [ "\$mode" = symbols ]; then
  printf '[{"symbolTable":{}}]\n'
  printf 'warning: replaced definition of helper\n' >&2
  exit 0
fi
exit 1
EOF
chmod +x "$out/fake_warn_stderr"
module_exit2 warning_stderr "$out/fake_warn_stderr" 'changed, replaced or ignored definition' green_promises


begin "caller runner: one caller with promised calls"
mkdir -p "$out/callers_i" "$out/callers_out"
for src in selftest/promise/callers/promises/*.c; do
  name="$(basename "$src" .c)"
  "$clang_bin" --sysroot="$sysroot_dir" -DCTEST_PROMISE_PROVE -E -std=c17 -I. "$src" -o "$out/callers_i/$name.i" 2> "$out/callers_pp.log" || fail "preprocess $src (caller promise)" "$out/callers_pp.log"
done
for src in selftest/promise/callers/*.c; do
  name="$(basename "$src" .c)"
  "$clang_bin" --sysroot="$sysroot_dir" -E -std=c17 -I. "$src" -o "$out/callers_i/$name.i" 2> "$out/callers_pp.log" || fail "preprocess $src (caller)" "$out/callers_pp.log"
done

callers_check() {
  local label="$1" want_rc="$2" unwind="$3" caller="$4" promises="$5" own="$6" sources="$7" expect="$8"
  local json="$out/callers_out/$label.json" log="$out/callers_out/$label.log" one="$out/callers_out/$label.one"
  local args=(--callers --every-caller --cbmc "$cbmc_bin" --cpp "$clang_bin" --sysroot "$sysroot_dir" --unwind "$unwind" --out "$json")
  local item
  for item in $promises; do args+=(--promise "$out/callers_i/$item.i"); done
  if [ -n "$own" ]; then args+=(--promise "$out/callers_i/$own.i"); fi
  for item in $sources; do args+=(--source "$out/callers_i/$item.i" --source-path "/work/$item.c"); done
  rm -f "$json"
  local rc=0
  "$runner" "${args[@]}" > "$log" 2>&1 || rc=$?
  [ "$rc" -eq "$want_rc" ] || fail "callers $label: exit $rc (want $want_rc)" "$log"
  if [ "$want_rc" -eq 2 ]; then
    [ ! -e "$json" ] || fail "callers $label wrote result file on exit 2"
  else
    jq -S -c --arg caller "$caller" '([.callers[] | select(.caller == $caller)][0] // {calls: []}) + {unwind, caller: $caller, others: [.callers[] | select(.caller != $caller)]}' "$json" > "$one" || fail "callers $label: no result" "$log"
    tool holds "$expect" "$one" || fail "callers $label: $(cat "$json" 2>/dev/null)"
  fi
}

callers_check direct_bad 1 4 caller f_promise "" direct_bad '.caller == "caller" and .unwind == 4 and .calls[0].callee == "f" and .calls[0].word == "not-shown" and .calls[0].input.value == 200'
callers_check between 1 4 between f_promise "" between '.calls[0].callee == "f" and .calls[0].word == "not-shown" and .calls[0].input.value > 100'
callers_check guard_good 0 4 caller f_promise "" guard_good '.calls[0].word == "shown"'
callers_check guard_bad 1 4 caller f_promise "" guard_bad '.calls[0].word == "not-shown" and .calls[0].input.value > 100'
callers_check if_good 0 4 caller f_promise "" if_good '.calls[0].word == "shown"'
callers_check own_good 0 4 caller f_promise caller_good_promise own_caller '.calls[0].word == "shown"'
callers_check own_weak 1 4 caller f_promise caller_weak_promise own_caller '.calls[0].word == "not-shown" and .calls[0].input.value > 100'
callers_check narrow 1 4 caller narrow_promise "" narrow_caller '.calls[0].callee == "narrow" and .calls[0].word == "not-shown"'
callers_check same_source 0 4 caller f_promise "" same_source '.calls[0].word == "shown"'
callers_check cross 1 4 caller f_promise "" "cross_caller cross_def" '.calls[0].word == "not-shown"'
callers_check static_like 0 4 caller f_promise "" "static_caller static_other" '.calls[0].word == "shown"'
callers_check loop_in 0 8 caller f_promise "" loop '.calls[0].word == "shown"'
callers_check loop_out 1 2 caller f_promise "" loop '.calls[0].word == "undecided" and .calls[0].reason == "bound"'
callers_check unreachable 1 4 caller f_promise "" unreachable '.calls[0].word == "undecided" and .calls[0].reason == "unreachable"'
callers_check ptr_param 1 4 caller f_promise "" ptr_param '.calls[0].word == "undecided" and .calls[0].reason == "caller-input"'
callers_check nobody 1 4 caller f_promise "" nobody '.calls[0].word == "undecided" and .calls[0].reason == "no-body"'
callers_check fptr 1 4 caller f_promise "" fptr '.calls[0].word == "undecided" and .calls[0].reason == "construct"'
callers_check macro 1 4 caller f_promise "" macro '.calls[0].word == "not-shown" and .calls[0].input.value == 200'
callers_check recursion 1 4 caller f_promise "" recursion '.calls[0].word == "undecided" and .calls[0].reason == "bound"'
callers_check side_effect 0 4 caller f_promise "" side '.calls[0].word == "shown"'
callers_check clean_shown 0 4 caller f_promise "" clean '.calls[0].word == "shown"'
callers_check static_read_before 0 4 caller f_promise "" static_read '.calls[0].word == "shown"'
callers_check state_bad 1 4 caller f_promise "" state '(.calls | length == 2) and ([.calls[].word] == ["not-shown", "not-shown"]) and (.calls[0].input.value | type == "number")'
callers_check state_local 1 4 caller f_promise "" lstat '(.calls | length == 2) and ([.calls[].word] == ["undecided", "undecided"]) and ([.calls[].reason] == ["state", "state"])'
callers_check state_pointer 1 4 caller f_promise "" leak '(.calls | length == 2) and ([.calls[].word] == ["undecided", "undecided"]) and ([.calls[].reason] == ["state", "state"])'
callers_check binding_pointer 1 4 caller "f_promise h_promise" "" outptr '.calls[0].callee == "h" and .calls[0].word == "undecided" and .calls[0].reason == "binding" and .calls[1].callee == "f" and .calls[1].word == "undecided" and .calls[1].reason == "binding"'
callers_check wrap_defined 0 4 caller f_promise "" wrap '.calls[0].word == "shown" and .fault == null'
callers_check caller_fault 1 4 caller f_promise "" ub '(.calls | length == 3) and ([.calls[].word] | all(. == "undecided")) and ([.calls[].reason] == ["caller-fault", "caller-fault", "caller-fault"]) and .fault.line == 5 and (.fault.file | contains("ub.c"))'
callers_check ternary_unreachable 1 4 caller f_promise "" ternary '.calls[0].word == "undecided" and .calls[0].reason == "unreachable"'
callers_check ternary_shown 0 4 caller f_promise "" ternary_good '.calls[0].word == "shown"'
callers_check promise_state 1 4 caller state_promise "" promise_state '.calls[1].word == "not-shown" and (.calls[1].input.value | type == "number")'
callers_check hidden_intptr 1 4 caller f_promise "" hidden_intptr '(.calls | length == 2) and ([.calls[].word] == ["undecided", "undecided"]) and ([.calls[].reason] == ["construct", "construct"])'
callers_check hidden_bytes 1 4 caller f_promise "" hidden_bytes '(.calls | length == 2) and ([.calls[].word] == ["undecided", "undecided"]) and ([.calls[].reason] == ["construct", "construct"])'
callers_check hidden_union 1 4 caller f_promise "" hidden_union '(.calls | length == 2) and ([.calls[].word] == ["undecided", "undecided"]) and ([.calls[].reason] == ["construct", "construct"])'
callers_check hidden_cell 1 4 caller f_promise "" hidden_cell '(.calls | length == 2) and ([.calls[].word] == ["undecided", "undecided"]) and ([.calls[].reason] == ["construct", "construct"])'
callers_check cast_back 1 4 caller f_promise "" cast_back '.calls[0].word == "undecided" and .calls[0].reason == "state"'
callers_check hidden_line 1 4 caller f_promise "" hidden_line '(.calls | length == 1) and .calls[0].word == "undecided" and .calls[0].reason == "construct"'
callers_check hidden_same_line 1 4 caller f_promise "" hidden_same_line '(.calls | length == 2) and ([.calls[].word] | index("shown") == null)'
callers_check hidden_fnptr 1 4 caller f_promise "" hidden_fnptr '(.calls | length == 2) and ([.calls[].word] == ["undecided", "undecided"]) and ([.calls[].reason] == ["construct", "construct"])'
callers_check hidden_fnbad 1 4 caller f_promise "" hidden_fnbad '(.calls | length == 1) and .calls[0].callee == "f" and .calls[0].word == "undecided" and .calls[0].reason == "construct"'
callers_check hidden_table 1 4 caller "f_promise narrow_promise" "" hidden_table '(.calls | length == 2) and ([.calls[].callee] | sort == ["f", "narrow"]) and ([.calls[].word] == ["undecided", "undecided"]) and ([.calls[].reason] == ["construct", "construct"])'
callers_check hidden_input 1 4 caller f_promise "" hidden_input '(.calls + [.others[].calls[]] | [.[] | [.callee, .line, .word, .reason]] == [["f", 4, "undecided", "construct"], ["f", 3, "undecided", "construct"]])'
callers_check helper_only 1 4 caller f_promise "" helper_only '.calls == [] and ([.others[] | [.caller, .calls[].word]] == [["helper", "not-shown"]])'
callers_check good_two 0 4 caller f_promise "" good_two '(.calls | length == 2) and ([.calls[].word] == ["shown", "shown"])'
callers_check good_loop 0 8 caller f_promise "" good_loop '(.calls | length == 1) and .calls[0].word == "shown"'
callers_check helper_read 0 4 caller f_promise "" helper_read '(.calls | length == 1) and .calls[0].word == "shown"'
callers_check ptr_null 0 4 caller f_promise "" ptr_null '(.calls | length == 1) and .calls[0].word == "shown"'
callers_check truth_value 0 4 caller f_promise "" truth_value '(.calls | length == 1) and .calls[0].word == "shown"'
callers_check memset_struct 0 4 caller f_promise "" memset_struct '(.calls | length == 1) and .calls[0].word == "shown"'
callers_check const_table 0 4 caller f_promise "" const_table '(.calls | length == 1) and .calls[0].word == "shown"'
callers_check name_collision 2 4 caller f_promise "" name_collision ''

begin "caller runner: every caller of a module"
mkdir -p "$out/every_i" "$out/every_out"
"$clang_bin" --sysroot="$sysroot_dir" -DCTEST_PROMISE_PROVE -E -std=c17 -I. selftest/promise/callers/promises/f_promise.c -o "$out/every_i/f_promise.i" 2> "$out/every_pp.log" || fail "preprocess f_promise (every)" "$out/every_pp.log"
"$clang_bin" --sysroot="$sysroot_dir" -DCTEST_PROMISE_PROVE -E -std=c17 -I. selftest/promise/every/own_caller_promise.c -o "$out/every_i/own_caller_promise.i" 2> "$out/every_pp.log" || fail "preprocess own_caller_promise (every)" "$out/every_pp.log"
"$clang_bin" --sysroot="$sysroot_dir" -DCTEST_PROMISE_PROVE -E -std=c17 -I. selftest/promise/every/marks_promise.c -o "$out/every_i/marks_promise.i" 2> "$out/every_pp.log" || fail "preprocess marks_promise (every)" "$out/every_pp.log"
for src in selftest/promise/every/module_*.c; do
  name="$(basename "$src" .c)"
  "$clang_bin" --sysroot="$sysroot_dir" -E -std=c17 -I. "$src" -o "$out/every_i/$name.i" 2> "$out/every_pp.log" || fail "preprocess $src (every)" "$out/every_pp.log"
done

every_check() {
  local label="$1" want_rc="$2" promises="$3" sources="$4" expect="$5"
  local json="$out/every_out/$label.json" log="$out/every_out/$label.log"
  local tool_cbmc="${EVERY_CBMCD:-$cbmc_bin}"
  local args=(--callers --every-caller --cbmc "$tool_cbmc" --cpp "$clang_bin" --sysroot "$sysroot_dir" --unwind 4 --out "$json")
  local item
  for item in $promises; do
    case $item in
      here:*) args+=(--promise-here "$out/every_i/${item#here:}.i") ;;
      *) args+=(--promise "$out/every_i/$item.i") ;;
    esac
  done
  for item in $sources; do args+=(--source "$out/every_i/$item.i" --source-path "/work/$item.c"); done
  rm -f "$json"
  local rc=0
  "${EVERY_RUNNER:-$runner}" "${args[@]}" > "$log" 2>&1 || rc=$?
  [ "$rc" -eq "$want_rc" ] || fail "every $label: exit $rc (want $want_rc)" "$log"
  if [ "$want_rc" -eq 2 ]; then
    [ ! -e "$json" ] || fail "every $label wrote result file on exit 2"
  else
    tool holds "$expect" "$json" || fail "every $label: $(cat "$json" 2>/dev/null)"
  fi
}

five_expect='.schema == "promise-module-callers/2" and .unwind == 4 and ([.callers[].caller] == ["shown_caller", "bad_caller", "guarded_caller", "own_caller", "undecided_caller"]) and ([.callers[].file] == ["selftest/promise/every/module_five.c", "selftest/promise/every/module_five.c", "selftest/promise/every/module_five.c", "selftest/promise/every/module_five.c", "selftest/promise/every/module_five.c"]) and ([.callers[].line] == [4, 5, 6, 7, 8]) and ([.callers[].calls | length] == [1, 1, 1, 1, 1]) and ([.callers[].calls[].callee] == ["f", "f", "f", "f", "f"]) and ([.callers[].calls[].word] == ["shown", "not-shown", "shown", "shown", "undecided"]) and .callers[1].calls[0].input.value == 200 and .callers[4].calls[0].reason == "caller-input" and .counts == {"callers": 5, "calls": 5, "shown": 3, "not-shown": 1, "undecided": 1, "undecided-reasons": {"caller-input": 1}}'
every_check module_five 1 "f_promise own_caller_promise" module_five "$five_expect"
every_check module_five_again 1 "f_promise own_caller_promise" module_five "$five_expect"
cmp "$out/every_out/module_five.json" "$out/every_out/module_five_again.json" || fail "module_five output is not the same bytes twice"
every_check module_none 0 "f_promise" module_none '.schema == "promise-module-callers/2" and .callers == [] and .counts == {"callers": 0, "calls": 0, "shown": 0, "not-shown": 0, "undecided": 0, "undecided-reasons": {}}'
every_check missing 1 "f_promise" module_missing '([.callers[] | {key: .caller, value: (.calls[0].reason // .calls[0].word)}] | from_entries) == {"guard_ends": "construct", "guard_missing": "no-body", "missing_after": "no-body", "missing_effect": "no-body", "missing_value": "no-body", "object_guard": "not-shown", "object_value": "not-shown", "whole": "shown"} and .counts.shown == 1'
every_check order_a 1 "f_promise" module_order_a '(.callers | map({key: .caller, value: .calls[0].word}) | from_entries) == {"fault_caller": "undecided", "good_caller": "shown"} and .counts == {"callers": 2, "calls": 2, "shown": 1, "not-shown": 0, "undecided": 1, "undecided-reasons": {"caller-fault": 1}}'
every_check order_b 1 "f_promise" module_order_b '(.callers | map({key: .caller, value: .calls[0].word}) | from_entries) == {"fault_caller": "undecided", "good_caller": "shown"} and .counts == {"callers": 2, "calls": 2, "shown": 1, "not-shown": 0, "undecided": 1, "undecided-reasons": {"caller-fault": 1}}'
jq -S -c '{callers: ([.callers[] | {caller, words: [.calls[].word], reasons: [.calls[].reason]}] | sort_by(.caller)), counts}' "$out/every_out/order_a.json" > "$out/every_out/order_a.norm"
jq -S -c '{callers: ([.callers[] | {caller, words: [.calls[].word], reasons: [.calls[].reason]}] | sort_by(.caller)), counts}' "$out/every_out/order_b.json" > "$out/every_out/order_b.norm"
cmp "$out/every_out/order_a.norm" "$out/every_out/order_b.norm" || fail "the order of functions changed an answer"
every_check table 1 "f_promise" module_table '.callers | length == 1 and .[0].caller == null and .[0].file == "selftest/promise/every/module_table.c" and .[0].line == 3 and (.[0].calls | length == 1) and .[0].calls[0].callee == "f" and .[0].calls[0].word == "undecided" and .[0].calls[0].reason == "construct"'
tool holds '.counts == {"callers": 1, "calls": 1, "shown": 0, "not-shown": 0, "undecided": 1, "undecided-reasons": {"construct": 1}}' "$out/every_out/table.json" || fail "table counts: $(cat "$out/every_out/table.json")"
every_check headers 1 "f_promise" module_headers '[.callers[] | [.caller, .line, .calls[0].word, .calls[0].reason]] == [["with_attribute", 4, "not-shown", null], ["gives_function", 5, "not-shown", null], ["in_parentheses", 6, "not-shown", null], ["known", 7, "shown", null]]'
every_check bigenum 1 "f_promise" module_bigenum '[.callers[] | [.caller, .line, .calls[0].word]] == [["after_big", 155, "not-shown"]]'
every_check oneline 1 "f_promise" module_oneline '[.callers[] | [.caller, (.calls | length)]] == [["one", 5], ["two", 2]]'
every_check attr 1 "f_promise" module_attr '[.callers[] | [.caller, .line, .calls[0].word, .calls[0].reason]] == [["attr_front_bad", 4, "not-shown", null], ["attr_front_good", 5, "shown", null], ["attr_mid_bad", 6, "not-shown", null], ["attr_mid_good", 7, "shown", null], ["attr_after_bad", 8, "not-shown", null], ["attr_after_good", 9, "shown", null]]'
every_check c23 1 "f_promise" module_c23 '[.callers[] | [.caller, .line, .calls[0].word, .calls[0].reason]] == [["c23_front_bad", 4, "undecided", "construct"], ["c23_front_good", 5, "undecided", "construct"], ["c23_mid_bad", 6, "undecided", "construct"], ["c23_mid_good", 7, "undecided", "construct"], ["c23_after_bad", 8, "undecided", "construct"], ["c23_after_good", 9, "undecided", "construct"]]'
every_check spec 1 "f_promise" module_spec '[.callers[] | [.caller, .line, .calls[0].word, .calls[0].reason]] == [["noreturn_bad", 4, "undecided", "construct"], ["noreturn_good", 5, "undecided", "construct"], ["static_inline_bad", 6, "not-shown", null], ["static_inline_good", 7, "shown", null], ["extern_inline_bad", 8, "not-shown", null], ["extern_inline_good", 9, "shown", null], ["extension_bad", 10, "not-shown", null], ["extension_good", 11, "shown", null]]'
every_check struct 1 "f_promise" module_struct '[.callers[] | [.caller, .line, .calls[0].word, .calls[0].reason]] == [["struct_named_bad", 7, "not-shown", null], ["struct_named_good", 8, "shown", null], ["union_named_bad", 9, "not-shown", null], ["union_named_good", 10, "shown", null], ["enum_named_bad", 11, "not-shown", null], ["enum_named_good", 12, "shown", null], ["pointer_bad", 13, "not-shown", null], ["pointer_good", 14, "shown", null], ["const_order_bad", 15, "not-shown", null], ["const_order_good", 16, "shown", null]]'
# A struct without a name that a function gives back is not compared with the one of the compiler.
every_check struct_anon 1 "f_promise" module_struct_anon '[.callers[] | [.caller, .line, .calls[0].word, .calls[0].reason]] == [["struct_anon_bad", 4, "undecided", "construct"], ["struct_anon_good", 5, "undecided", "construct"]]'
every_check paren 1 "f_promise" module_paren '[.callers[] | [.caller, .line, .calls[0].word, .calls[0].reason]] == [["paren_bad", 4, "not-shown", null], ["paren_good", 5, "shown", null], ["fnptr_bad", 6, "not-shown", null], ["fnptr_good", 7, "shown", null], ["arrptr_bad", 8, "not-shown", null], ["arrptr_good", 9, "shown", null]]'
every_check oldstyle 1 "f_promise" module_oldstyle '[.callers[] | [.caller, .line, .calls[0].word, .calls[0].reason]] == [[null, 4, "undecided", "construct"], [null, 5, "undecided", "construct"]]'
every_check static_ab 1 "f_promise" "module_static_a module_static_b" '[.callers[] | [.caller, .file, .line, .calls[0].word, .calls[0].reason]] == [["helper", "selftest/promise/every/module_static_a.c", 4, "shown", null], ["helper", "selftest/promise/every/module_static_b.c", 3, "not-shown", null]]'
every_check static_ba 1 "f_promise" "module_static_b module_static_a" '[.callers[] | [.caller, .file, .line, .calls[0].word, .calls[0].reason]] == [["helper", "selftest/promise/every/module_static_a.c", 4, "shown", null], ["helper", "selftest/promise/every/module_static_b.c", 3, "not-shown", null]]'
cmp "$out/every_out/static_ab.json" "$out/every_out/static_ba.json" || fail "static helper order changed the result"
every_check shared_same_ab 1 "f_promise" "module_shared_same_a module_shared_same_b" '[.callers[] | [.caller, .file, .line, .calls[0].word, .calls[0].reason]] == [["shared_same", "selftest/promise/every/shared_same.h", 3, "not-shown", null]]'
every_check shared_same_ba 1 "f_promise" "module_shared_same_b module_shared_same_a" '[.callers[] | [.caller, .file, .line, .calls[0].word, .calls[0].reason]] == [["shared_same", "selftest/promise/every/shared_same.h", 3, "not-shown", null]]'
cmp "$out/every_out/shared_same_ab.json" "$out/every_out/shared_same_ba.json" || fail "shared same header order changed the result"
every_check shared_diff_ab 1 "f_promise" "module_shared_diff_a module_shared_diff_b" '[.callers[] | [.caller, .file, .line, .calls[0].word, .calls[0].reason]] == [["shared_diff", "selftest/promise/every/shared_diff.h", 6, "not-shown", null]]'
every_check shared_diff_ba 1 "f_promise" "module_shared_diff_b module_shared_diff_a" '[.callers[] | [.caller, .file, .line, .calls[0].word, .calls[0].reason]] == [["shared_diff", "selftest/promise/every/shared_diff.h", 6, "not-shown", null]]'
cmp "$out/every_out/shared_diff_ab.json" "$out/every_out/shared_diff_ba.json" || fail "shared differing header order changed the result"

begin "every caller: names, constructs and large prover output"
empty_every='.schema == "promise-module-callers/2" and .callers == [] and .counts == {"callers": 0, "calls": 0, "shown": 0, "not-shown": 0, "undecided": 0, "undecided-reasons": {}} and (.sources | length == 1)'
no_prover="$out/every_no_prover"
printf '#!/bin/sh\nprintf called >> "%s"\nexit 99\n' "$out/every_no_prover.log" > "$no_prover"
chmod +x "$no_prover"
: > "$out/every_no_prover.log"
for name in name_string name_comment name_prototype name_dropped; do
  EVERY_CBMCD="$no_prover" every_check "$name" 0 "f_promise" "module_$name" "$empty_every"
done
[ ! -s "$out/every_no_prover.log" ] || fail "a name that is only a string, comment, prototype or dropped macro argument started the prover"
every_check name_member 1 "f_promise" module_name_member '([.callers[] | [.caller, .file, .line, [.calls[] | [.callee, .line, .word, .reason]]]] == [[null, "selftest/promise/every/module_name_member.c", 2, [["f", 2, "undecided", "construct"]]]]) and .counts == {"callers": 1, "calls": 1, "shown": 0, "not-shown": 0, "undecided": 1, "undecided-reasons": {"construct": 1}}'
every_check name_table 1 "f_promise" module_name_table '([.callers[] | [.caller, .file, .line, [.calls[] | [.callee, .line, .word, .reason]]]] == [[null, "selftest/promise/every/module_name_table.c", 3, [["f", 3, "undecided", "construct"]]]]) and .counts == {"callers": 1, "calls": 1, "shown": 0, "not-shown": 0, "undecided": 1, "undecided-reasons": {"construct": 1}}'
every_check name_address 1 "f_promise" module_name_address '([.callers[] | [.caller, .file, .line, [.calls[] | [.callee, .line, .word, .reason]]]] == [[null, "selftest/promise/every/module_name_address.c", 3, [["f", 3, "undecided", "construct"]]]]) and .counts == {"callers": 1, "calls": 1, "shown": 0, "not-shown": 0, "undecided": 1, "undecided-reasons": {"construct": 1}}'
every_check name_local 1 "f_promise" module_name_local '([.callers[] | [.caller, .file, .line, [.calls[] | [.callee, .line, .word, .reason]]]] == [["local", "selftest/promise/every/module_name_local.c", 3, [["f", 3, "undecided", "construct"], ["f", 3, "undecided", "construct"]]]]) and .counts == {"callers": 1, "calls": 2, "shown": 0, "not-shown": 0, "undecided": 2, "undecided-reasons": {"construct": 2}}'
volatile_unrelated='([.callers[] | [.caller, .file, .line, [.calls[] | [.callee, .line, .word, .reason]]]] == [["plain_bad", "selftest/promise/every/module_volatile_unrelated.c", 4, [["f", 4, "not-shown", null]]], ["plain_good", "selftest/promise/every/module_volatile_unrelated.c", 5, [["f", 5, "shown", null]]]]) and .counts == {"callers": 2, "calls": 2, "shown": 1, "not-shown": 1, "undecided": 0, "undecided-reasons": {}}'
every_check volatile_unrelated 1 "f_promise" module_volatile_unrelated "$volatile_unrelated"
every_check volatile_caller 1 "f_promise" module_volatile_caller '([.callers[] | [.caller, .file, .line, [.calls[] | [.callee, .line, .word, .reason]]]] == [["with_volatile", "selftest/promise/every/module_volatile_caller.c", 3, [["f", 3, "undecided", "construct"]]], ["plain_good", "selftest/promise/every/module_volatile_caller.c", 4, [["f", 4, "shown", null]]]]) and .counts == {"callers": 2, "calls": 2, "shown": 1, "not-shown": 0, "undecided": 1, "undecided-reasons": {"construct": 1}}'
every_check volatile_helper 1 "f_promise" module_volatile_helper '([.callers[] | [.caller, .file, .line, [.calls[] | [.callee, .line, .word, .reason]]]] == [["caller", "selftest/promise/every/module_volatile_helper.c", 4, [["f", 4, "undecided", "construct"]]], ["other", "selftest/promise/every/module_volatile_helper.c", 5, [["f", 5, "shown", null]]]]) and .counts == {"callers": 2, "calls": 2, "shown": 1, "not-shown": 0, "undecided": 1, "undecided-reasons": {"construct": 1}}'
every_check volatile_file 1 "f_promise" module_volatile_file '([.callers[] | [.caller, .file, .line, [.calls[] | [.callee, .line, .word, .reason]]]] == [["good", "selftest/promise/every/module_volatile_file.c", 4, [["f", 4, "undecided", "construct"]]], ["bad", "selftest/promise/every/module_volatile_file.c", 5, [["f", 5, "undecided", "construct"]]]]) and .counts == {"callers": 2, "calls": 2, "shown": 0, "not-shown": 0, "undecided": 2, "undecided-reasons": {"construct": 2}}'
every_check volatile_sameline 1 "f_promise" module_volatile_sameline '([.callers[] | [.caller, .file, .line, [.calls[] | [.callee, .line, .word, .reason]]]] == [["clean", "selftest/promise/every/module_volatile_sameline.c", 3, [["f", 3, "shown", null]]], ["with_construct", "selftest/promise/every/module_volatile_sameline.c", 3, [["f", 3, "undecided", "construct"]]]]) and .counts == {"callers": 2, "calls": 2, "shown": 1, "not-shown": 0, "undecided": 1, "undecided-reasons": {"construct": 1}}'
every_check construct_builtin 1 "f_promise" module_construct_builtin '([.callers[] | [.caller, .file, .line, [.calls[] | [.callee, .line, .word, .reason]]]] == [["pop", "selftest/promise/every/module_construct_builtin.c", 3, [["f", 3, "undecided", "construct"]]], ["plain", "selftest/promise/every/module_construct_builtin.c", 4, [["f", 4, "shown", null]]]]) and .counts == {"callers": 2, "calls": 2, "shown": 1, "not-shown": 0, "undecided": 1, "undecided-reasons": {"construct": 1}}'
every_check construct_alias 1 "f_promise" module_construct_alias '([.callers[] | [.caller, .file, .line, [.calls[] | [.callee, .line, .word, .reason]]]] == [["caller", "selftest/promise/every/module_construct_alias.c", 5, [["f", 5, "undecided", "construct"]]]]) and .counts == {"callers": 1, "calls": 1, "shown": 0, "not-shown": 0, "undecided": 1, "undecided-reasons": {"construct": 1}}'
every_check long_names 0 "f_promise" module_long_names '([.callers[] | [.caller, .file, .line, [.calls[] | [.callee, .line, .word, .reason]]]] == [["caller", "selftest/promise/every/module_long_names.c", 7, [["f", 7, "shown", null]]]]) and .counts == {"callers": 1, "calls": 1, "shown": 1, "not-shown": 0, "undecided": 0, "undecided-reasons": {}}'
table_every='([.callers[] | [.caller, .file, .line, [.calls[] | [.callee, .line, .word, .reason]]]] == [[null, "selftest/promise/every/module_name_table.c", 3, [["f", 3, "undecided", "construct"]]]]) and .counts == {"callers": 1, "calls": 1, "shown": 0, "not-shown": 0, "undecided": 1, "undecided-reasons": {"construct": 1}}'
big_sym="$out/every_big_sym.json"
big_goto="$out/every_big_goto.json"
awk 'BEGIN { printf "["; for (i = 0; i < 300000; i++) printf "{\"k\":0},"; printf "{\"symbolTable\":{}}]\n" }' > "$big_sym"
awk 'BEGIN { printf "["; for (i = 0; i < 300000; i++) printf "{\"k\":0},"; printf "{\"functions\":[]}]\n" }' > "$big_goto"
cat > "$out/every_fake_big_nodes" <<EOF
#!/bin/sh
case " \$* " in
  *" --show-goto-functions "*) /bin/cat "$big_goto" ;;
  *) /bin/cat "$big_sym" ;;
esac
exit 0
EOF
chmod +x "$out/every_fake_big_nodes"
EVERY_CBMCD="$out/every_fake_big_nodes" every_check big_nodes 1 "f_promise" module_name_table "$table_every"
too_many_nodes="$out/every_too_many_nodes.json"
awk 'BEGIN { printf "["; for (i = 0; i < 4200000; i++) printf "{\"k\":0},"; printf "{\"symbolTable\":{}}]\n" }' > "$too_many_nodes"
cat > "$out/every_fake_too_many_nodes" <<EOF
#!/bin/sh
case " \$* " in
  *" --show-goto-functions "*) /bin/cat "$big_goto" ;;
  *) /bin/cat "$too_many_nodes" ;;
esac
exit 0
EOF
chmod +x "$out/every_fake_too_many_nodes"
EVERY_CBMCD="$out/every_fake_too_many_nodes" every_check node_limit 2 "f_promise" module_name_table ''
grep -qF -- 'node limit of 8388608' "$out/every_out/node_limit.log" || fail "node limit reason: $(cat "$out/every_out/node_limit.log")"
printf '[{"messageType":"STATUS-MESSAGE","messageText":"line one\nline two"},{"symbolTable":{}}]\n' > "$out/every_raw_sym.json"
printf '[{"messageType":"STATUS-MESSAGE","messageText":"tab\there"},{"functions":[]}]\n' > "$out/every_raw_goto.json"
cat > "$out/every_fake_raw_control" <<EOF
#!/bin/sh
case " \$* " in
  *" --show-goto-functions "*) /bin/cat "$out/every_raw_goto.json" ;;
  *) /bin/cat "$out/every_raw_sym.json" ;;
esac
exit 0
EOF
chmod +x "$out/every_fake_raw_control"
EVERY_CBMCD="$out/every_fake_raw_control" every_check raw_control 1 "f_promise" module_name_table "$table_every"
printf '[{"messageType":"STATUS-MESSAGE"' > "$out/every_truncated.json"
cat > "$out/every_fake_truncated" <<EOF
#!/bin/sh
/bin/cat "$out/every_truncated.json"
exit 0
EOF
chmod +x "$out/every_fake_truncated"
EVERY_CBMCD="$out/every_fake_truncated" every_check truncated_output 2 "f_promise" module_name_table ''
grep -qF -- 'truncated' "$out/every_out/truncated_output.log" || fail "truncated output reason: $(cat "$out/every_out/truncated_output.log")"
big_output_sym="$out/every_big_output_sym.json"
tr_bin="$(command -v tr)"
{
  printf '[{"messageType":"STATUS-MESSAGE","messageText":"'
  "$head_bin" -c 70000000 /dev/zero | "$tr_bin" '\0' a
  printf '"},{"symbolTable":{}}]\n'
} > "$big_output_sym"
cat > "$out/every_fake_big_output" <<EOF
#!/bin/sh
case " \$* " in
  *" --show-goto-functions "*) /bin/cat "$big_goto" ;;
  *) /bin/cat "$big_output_sym" ;;
esac
exit 0
EOF
chmod +x "$out/every_fake_big_output"
EVERY_CBMCD="$out/every_fake_big_output" every_check big_output 1 "f_promise" module_name_table "$table_every"
cat > "$out/every_fake_too_big_output" <<EOF
#!/bin/sh
printf '[{"messageType":"STATUS-MESSAGE","messageText":"'
"$head_bin" -c 269000000 /dev/zero | "$tr_bin" '\\0' a
printf '"}]\n'
exit 0
EOF
chmod +x "$out/every_fake_too_big_output"
EVERY_CBMCD="$out/every_fake_too_big_output" every_check output_limit 2 "f_promise" module_name_table ''
grep -qF -- 'output exceeds the limit of 268435456 bytes' "$out/every_out/output_limit.log" || fail "output limit reason: $(cat "$out/every_out/output_limit.log")"
cat > "$out/every_json_control.c" <<'EOF'
#include "json.h"
#include <string.h>
int main(void)
{
    const char raw[] = "{\"a\":\"x" "\n" "y\"}";
    json_doc_t doc;
    if (!json_parse(raw, strlen(raw), &doc)) {
        return 1;
    }
    json_free(&doc);
    const char cut[] = "[{\"a\":";
    if (json_parse(cut, strlen(cut), &doc)) {
        return 2;
    }
    if (strstr(json_last_error(), "truncated") == NULL) {
        return 3;
    }
    return 0;
}
EOF
"$clang_bin" --sysroot="$sysroot_dir" -std=c17 -fuse-ld=lld -Ipromise -o "$out/every_json_control" "$out/every_json_control.c" promise/json.c || fail "cannot build json control test"
"$out/every_json_control" || fail "json parser raw control or truncation check"
"$runner" --callers --every-caller --cbmc "$cbmc_bin" --cpp "$clang_bin" --sysroot "$sysroot_dir" --unwind 4 --out "$out/every_out/cost.json" --cost "$out/every_out/cost.cost" --promise "$out/every_i/f_promise.i" --promise "$out/every_i/own_caller_promise.i" --source "$out/every_i/module_five.i" --source-path "/work/module_five.c" > "$out/every_out/cost.log" 2>&1 || true
tool holds '(.schema == "promise-cost/1") and ((.counter == "perf_event_open" and (.instructions | type) == "number" and .instructions > 0) or (.counter == "unavailable" and .instructions == null))' "$out/every_out/cost.cost" || fail "every-caller cost: $(cat "$out/every_out/cost.cost" 2>/dev/null)"

begin "every caller: names of symbols, readings of the language, limits of the prover"
entries='[.callers[] | [.caller, .line, .calls[0].word, .calls[0].reason]]'
for name in label split text body alias bracket weak extname pragma macro header; do
  every_check "bind_$name" 2 "f_promise" "module_bind_$name" ''
  grep -qF -- 'can bind the name of a promised function' "$out/every_out/bind_$name.log" || fail "bind_$name reason: $(cat "$out/every_out/bind_$name.log")"
done
every_check bind_operand 2 "f_promise" module_bind_operand ''
grep -qF -- 'cannot be read with certainty' "$out/every_out/bind_operand.log" || fail "bind_operand reason: $(cat "$out/every_out/bind_operand.log")"
every_check bind_other 0 "f_promise" module_bind_other "$entries"' == [["caller", 4, "shown", null]]'
every_check bind_outside 1 "f_promise" module_bind_outside "$entries"' == [["caller", 4, "undecided", "construct"]]'
every_check tool_headers 1 "f_promise" module_tool_headers "$entries"' == [["good", 7, "shown", null], ["bad", 8, "not-shown", null]]'
every_check order 1 "f_promise" module_order "$entries"' == [["direct", 5, "undecided", "construct"], ["reaches", 6, "undecided", "construct"], ["good", 7, "shown", null]]'
every_check enum 1 "f_promise" module_enum "$entries"' == [["below", 4, "undecided", "construct"], ["good", 5, "shown", null]]'
every_check generic 1 "f_promise" module_generic "$entries"' == [["select", 4, "undecided", "construct"], ["good", 5, "shown", null]]'
every_check bits 1 "f_promise" module_bits "$entries"' == [["local", 3, "undecided", "construct"], ["good", 4, "shown", null]]'
every_check bits_file 1 "f_promise" module_bits_file "$entries"' == [["caller", 4, "undecided", "construct"]]'
every_check taken 1 "f_promise" module_taken "$entries"' == [["caller", 6, "undecided", "construct"], ["good", 7, "shown", null]]'
every_check taken_plain 0 "f_promise" module_taken_plain "$entries"' == [["caller", 6, "shown", null]]'
every_check guarded 1 "f_promise" module_guarded "$entries"' == [["caller", 3, "undecided", "construct"]]'
every_check recursion 1 "f_promise" module_recursion "$entries"' == [["caller", 6, "undecided", "construct"], ["good", 7, "shown", null]]'
every_check inline 1 "f_promise" module_inline "$entries"' == [["caller", 2, "undecided", "construct"], ["good", 3, "shown", null]]'
every_check own_body 1 "f_promise" "module_own_body_a module_own_body_b" "$entries"' == [["caller", 3, "undecided", "construct"]]'
every_check own_body_plain 0 "f_promise" "module_own_body_a module_own_body_c" "$entries"' == [["caller", 3, "shown", null]]'

begin "every caller: what the promise of a caller may take for true"
every_dir=selftest/promise/every
words='[.callers[] | [.caller, (.calls[] | .callee, .line, .word, .reason)]]'
promise_text() { # promise_text FILE NAME FLAG...: a promise of every/ with another `requires` or another NAME_run
  "$clang_bin" --sysroot="$sysroot_dir" -DCTEST_PROMISE_PROVE -E -std=c17 -I. "${@:3}" "$every_dir/$1_promise.c" -o "$out/every_i/$2.i" 2> "$out/every_pp.log" || fail "preprocess $2 (every)" "$out/every_pp.log"
}
step_case() { # step_case LABEL EXPECT FLAG...: f, called by step, whose promise has FLAG..., called by near with a value that fits and by far with one up to 999
  promise_text step "step_$1" "${@:3}"
  every_check "step_$1" 1 "f_promise step_$1" module_step "$words == $2"
}
bound='[["step", "f", 4, "shown", null], ["near", "step", 5, "shown", null], ["far", "step", 6, "not-shown", null]]'
unbound='[["step", "f", 4, "not-shown", null], ["near", "step", 5, "undecided", "binding"], ["far", "step", 6, "undecided", "binding"]]'
step_case plain "$bound"
step_case cast "$bound" '-DSTEP_RUN={ got->result = step((uint32_t)given->value); }'
step_case narrowed "$bound" '-DSTEP_RUN={ got->result = step((uint8_t)given->value); }'
step_case dropped "$bound" '-DSTEP_RUN={ (void)got; (void)step(given->value); }'
step_case always '[["step", "f", 4, "not-shown", null], ["near", "step", 5, "shown", null], ["far", "step", 6, "shown", null]]' -DSTEP_FORM=STEP_ANY
# A `requires` that may stop the program is refused, and with it every call that its promise is about.
step_case stops '[["step", "f", 4, "undecided", "construct"], ["near", "step", 5, "undecided", "construct"], ["far", "step", 6, "undecided", "construct"]]' -DSTEP_FORM=STEP_STOPS
step_case guard "$unbound" -DSTEP_FORM=STEP_WIDE '-DSTEP_RUN={ got->result = 0U; if (given->value <= 100U) { got->result = step(given->value); } }'
step_case trap "$unbound" -DSTEP_FORM=STEP_WIDE '-DSTEP_RUN={ if (given->value > 100U) { __builtin_trap(); } got->result = step(given->value); }'
step_case returns "$unbound" -DSTEP_FORM=STEP_WIDE '-DSTEP_RUN={ return; got->result = step(given->value); }'
step_case block "$unbound" -DSTEP_FORM=STEP_WIDE '-DSTEP_RUN={ { got->result = step(given->value); } }'
step_case calculated "$unbound" '-DSTEP_RUN={ got->result = step(given->value % 100U); }'
step_case constant "$unbound" '-DSTEP_RUN={ got->result = step(5U); }'
promise_text step step_before -DSTEP_FORM=STEP_WIDE '-DSTEP_RUN={ (void)settle(5U); got->result = step(given->value); }'
promise_text step step_settles -DSTEP_FORM=STEP_SETTLES
every_check state_plain 1 "f_promise step_plain" module_step_state "$words"' == [["step", "f", 7, "not-shown", null], ["near", "step", 8, "shown", null]]'
every_check state_before 1 "f_promise step_before" module_step_state "$words"' == [["step", "f", 7, "not-shown", null], ["near", "step", 8, "undecided", "binding"]]'
every_check state_settles 1 "f_promise step_settles" module_step_state "$words"' == [["step", "f", 7, "undecided", "construct"], ["near", "step", 8, "undecided", "construct"]]'
promise_text pair pair_plain
promise_text pair pair_twice '-DPAIR_RUN={ got->result = pair(given->right, given->right); }'
every_check member_once 0 "f_promise pair_plain" module_member_twice "$words"' == [["pair", "f", 4, "shown", null], ["near", "pair", 5, "shown", null]]'
every_check member_twice 1 "f_promise pair_twice" module_member_twice "$words"' == [["pair", "f", 4, "not-shown", null], ["near", "pair", 5, "undecided", "binding"]]'
every_check step_name 1 "f_promise step_plain" module_step_name "$words"' == [["step", "f", 4, "undecided", "construct"], ["near", "step", 5, "undecided", "construct"]]'
every_check self 1 step_plain module_step_self "$words"' == [["step", "step", 4, "not-shown", null], ["near", "step", 6, "shown", null]]'
"$clang_bin" --sysroot="$sysroot_dir" -E -std=c17 -I. -DCYCLE_MORE=2U "$every_dir/module_cycle.c" -o "$out/every_i/module_cycle_breaks.i" || fail "preprocess module_cycle (breaks)"
conditions='[.callers[] | [.caller, (.calls[] | .callee, .under)]]'
every_check under_own 1 "f_promise step_plain" module_step "$conditions"' == [["step", "f", "step"], ["near", "step", null], ["far", "step", null]]'
every_check under_nothing 1 "f_promise step_plain" module_step_limit "$conditions"' == [["step", "f", null], ["near", "step", null], ["low", "step", null]]'
every_check under_cycle 0 "step_plain pair_plain" module_cycle "$conditions"' == [["step", "pair", "step"], ["pair", "step", "pair"]]'
every_check under_taken 1 "f_promise step_plain" module_step_taken "$conditions"' == [["step", "f", "step"], ["taken", "step", null]] and .callers[1].calls[0].reason == "construct"'
step_case table "$bound" -DSTEP_FORM=STEP_TABLE
for form in HELPER ADDRESS; do # a `requires` that reads or names what can change
  promise_text step "step_$form" "-DSTEP_FORM=STEP_$form"
  every_check "step_$form" 1 "f_promise step_$form" module_step_limit "$words"' == [["step", "f", 8, "shown", null], ["near", "step", 9, "undecided", "state"], ["low", "step", 11, "undecided", "state"]]'
done
for form in LIMIT BEHIND; do # one that reads an object of the module
  promise_text step "step_$form" "-DSTEP_FORM=STEP_$form"
  every_check "step_$form" 1 "f_promise step_$form" module_step_limit "$words"' == [["step", "f", 8, "undecided", "construct"], ["near", "step", 9, "undecided", "construct"], ["low", "step", 11, "undecided", "construct"]]'
done
every_check two_promises 2 "step_plain step_cast" module_step ''
grep -qF -- 'step has two promises: a call is checked against one, so keep one of them' "$out/every_out/two_promises.log" || fail "two_promises reason: $(cat "$out/every_out/two_promises.log")"
real_case() { # real_case LABEL RC WORD REASON FLAG...: a call with -0.0 of a function that takes a floating number
  promise_text real "real_$1" "${@:5}"
  every_check "real_$1" "$2" "real_$1" module_real "$words == [[\"low\", \"real\", 5, \"$3\", $4]]"
}
real_case plain 1 undecided '"construct"'
real_case float 1 undecided '"construct"' -DREAL_MEMBER=float
real_case whole 1 undecided '"construct"' -DREAL_MEMBER=int32_t
every_check cycle 0 "step_plain pair_plain" module_cycle "$words"' == [["step", "pair", 7, "shown", null], ["pair", "step", 8, "shown", null]]'
every_check cycle_breaks 1 "step_plain pair_plain" module_cycle_breaks "$words"' == [["step", "pair", 7, "shown", null], ["pair", "step", 8, "not-shown", null]]'

begin "every caller: every use has a line, programs with main, the module of a promise"
hidden_both='[[null, "f", 6, "undecided", "construct"], [null, "step", 7, "undecided", "construct"], ["set", "f", 9, "undecided", "construct", "step", 10, "undecided", "construct"], ["near", "f", 12, "undecided", "construct", "step", 12, "undecided", "construct"]]'
every_check hidden_both 1 "f_promise step_plain" module_hidden_both "$words == $hidden_both"
every_check arrow 1 f_promise module_arrow "$words"' == [["bad", "f", 3, "not-shown", null]]'
mkdir -p "$out/every_lossy"
cp promise/*.c promise/*.h "$out/every_lossy/"
sed -i 's/ && record_outside(spool, error)//' "$out/every_lossy/callers_module.c"
! cmp -s promise/callers_module.c "$out/every_lossy/callers_module.c" || fail "the runner that loses a line is the runner itself"
"$clang_bin" --sysroot="$sysroot_dir" -std=c17 -w -fuse-ld=lld -I"$out/every_lossy" -I. -Inative/scan -o "$out/every_lossy/run" "$out/every_lossy"/*.c native/scan/promise_discover.c || fail "cannot build the runner that loses a line"
EVERY_RUNNER="$out/every_lossy/run" every_check lost_line 2 "f_promise step_plain" module_hidden_both ''
grep -qF -- 'a use of f has no line in the result: selftest/promise/every/module_hidden_both.c:6' "$out/every_out/lost_line.log" || fail "lost_line reason: $(cat "$out/every_out/lost_line.log")"
every_check main 0 f_promise module_main "$words"' == [["main", "f", 3, "shown", null]]'
every_check main_words 1 f_promise module_main_words "$words"' == [["good", "f", 4, "shown", null], ["bad", "f", 5, "not-shown", null], ["main", "f", 6, "undecided", "caller-input"]]'
every_check defined_here 1 "f_promise here:step_plain" module_step "$words == $bound"
every_check defined_below 2 "here:f_promise step_plain" module_step ''
grep -qF -- 'the promise of f belongs to the module that defines it' "$out/every_out/defined_below.log" || fail "defined_below reason: $(cat "$out/every_out/defined_below.log")"
every_check defined_unused 2 here:f_promise module_other_use ''
every_check defined_nowhere 2 here:step_plain module_main ''

# prover_with LABEL FLAG NUMBER ACTION: the real prover, but ACTION in place of its call NUMBER with FLAG
prover_with() {
  local label="$1" flag="$2" number="$3" action="$4"
  printf '0\n' > "$out/every_count_$label"
  cat > "$out/every_with_$label" <<EOF
#!/bin/sh
case " \$* " in
  *" $flag "*)
    read -r count < "$out/every_count_$label"
    count=\$((count + 1))
    printf '%s\\n' "\$count" > "$out/every_count_$label"
    if [ "\$count" -eq $number ]; then
      $action
    fi ;;
esac
exec "$cbmc_bin" "\$@"
EOF
  chmod +x "$out/every_with_$label"
}
# pair_with LABEL FLAG NUMBER ACTION WANT_RC EXPECT: a module with two shown callers, `first` before `second`
pair_with() {
  prover_with "$1" "$2" "$3" "$4"
  EVERY_CBMCD="$out/every_with_$1" every_check "$1" "$5" "f_promise" module_pair "$6"
  local count
  read -r count < "$out/every_count_$1"
  [ "$count" -ge "$3" ] || fail "every $1: the prover was called $count times with $2"
}
both_shown="$entries"' == [["first", 3, "shown", null], ["second", 4, "shown", null]] and .counts.calls == 2'
first_open="$entries"' == [["first", 3, "undecided", "no-verdict"], ["second", 4, "shown", null]] and .counts.calls == 2'
say_memory="printf '[{\"messageText\":\"Out of memory\",\"messageType\":\"ERROR\"}]\\n'; exit 6"
say_much="printf '[{\"messageText\":\"'; \"$head_bin\" -c 269000000 /dev/zero | \"$tr_bin\" '\\0' a; printf '\"}]\\n'; exit 0"
pair_with pair_real --unwinding-assertions 1 ':' 0 "$both_shown"
pair_with symbols_time --show-symbol-table 3 'kill -XCPU $$' 1 "$first_open"
pair_with symbols_damaged --show-symbol-table 3 "printf '[{\"symbolTable\":7}]\\n'; exit 0" 2 ''
for flag in --show-goto-functions --cover --unwinding-assertions; do
  number=1
  [ "$flag" != --show-goto-functions ] || number=2
  pair_with "time$flag" "$flag" "$number" 'kill -XCPU $$' 1 "$first_open"
  pair_with "memory$flag" "$flag" "$number" "$say_memory" 1 "$first_open"
  pair_with "much$flag" "$flag" "$number" "$say_much" 1 "$first_open"
  pair_with "cut$flag" "$flag" "$number" "printf '[{\"messageType\":'; exit 0" 2 ''
  pair_with "empty$flag" "$flag" "$number" 'exit 0' 2 ''
  pair_with "six$flag" "$flag" "$number" "printf '[{\"messageText\":\"other\",\"messageType\":\"ERROR\"}]\\n'; exit 6" 2 ''
  pair_with "killed$flag" "$flag" "$number" 'kill -KILL $$' 2 ''
done
pair_with status_disagrees --unwinding-assertions 1 "printf '[{\"result\":[]},{\"cProverStatus\":\"failure\"}]\\n'; exit 0" 2 ''
grep -qF -- "prover status disagrees with exit code" "$out/every_out/status_disagrees.log" || fail "status_disagrees reason: $(cat "$out/every_out/status_disagrees.log")"
pair_with result_missing --unwinding-assertions 1 "printf '[{\"result\":[]},{\"cProverStatus\":\"success\"}]\\n'; exit 0" 2 ''
for action in "printf '[{\"messageType\":'; exit 0" 'kill -XCPU $$'; do
  pair_with discovery_fails --show-goto-functions 1 "$action" 2 ''
  pair_with first_symbols_fail --show-symbol-table 1 "$action" 2 ''
done

begin "every caller: no refusal gets lost on the way to a caller"
every_check assertion 1 "f_promise" module_assertion '[.callers[] | [.caller, .calls[0].word, .calls[0].reason]] == [["good", "shown", null], ["bad", "undecided", "construct"]]'
every_check assertion_type 1 "f_promise" module_assertion_type '[.callers[] | [.caller, .calls[0].word, .calls[0].reason]] == [["caller", "undecided", "construct"]]'
every_check member_alias 0 "f_promise" module_member_alias '[.callers[] | [.caller, .calls[0].word]] == [["good", "shown"]]'
every_check member_alias_symbol 1 "f_promise" module_member_alias_symbol '[.callers[] | [.caller, .calls[0].word, .calls[0].reason]] == [["caller", "undecided", "construct"], ["good", "undecided", "construct"]]'
every_check open_values 1 "f_promise" module_open_values '[.callers[] | [.caller, .calls[0].word, .calls[0].reason]] == [["good_sign", "shown", null], ["bad_sign", "not-shown", null], ["good_number", "undecided", "construct"], ["bad_number", "undecided", "construct"], ["good_places", "shown", null], ["bad_places", "not-shown", null], ["good_copy", "shown", null], ["bad_copy", "undecided", "caller-fault"]]'
every_check places 1 "f_promise" module_places '[.callers[] | [.caller, .calls[0].word, .calls[0].reason]] == [[null, "undecided", "construct"], ["good_entry", "shown", null], ["bad_entry", "undecided", "caller-fault"], ["bad_promised_entry", "undecided", "construct"], ["good_copy", "shown", null], ["bad_copy", "undecided", "caller-fault"], ["good_distance", "shown", null], ["bad_distance", "undecided", "caller-fault"], ["odd_distance", "undecided", "caller-fault"], ["good_type", "shown", null], ["bad_type", "not-shown", null], ["good_member", "shown", null], ["bad_member", "undecided", "caller-fault"], ["bad_row", "undecided", "caller-fault"]]'
every_check numbers 1 "f_promise" module_numbers '[.callers[] | [.caller, .calls[0].word, .calls[0].reason]] == [["good_number", "undecided", "construct"], ["good_integer", "shown", null], ["bad_number", "undecided", "construct"], ["bad_sum", "undecided", "construct"], ["bad_wrap", "not-shown", null]]'
every_check no_return 1 "f_promise" module_no_return '[.callers[] | [.caller, .calls[0].word, .calls[0].reason]] == [["bad", "undecided", "caller-fault"], ["good", "shown", null]]'
every_check header_part 1 "f_promise" module_header_part '[.callers[] | [.caller, .calls[0].word, .calls[0].reason]] == [["bad", "not-shown", null], ["caller", "undecided", "construct"], ["caller_held", "undecided", "construct"], ["good", "shown", null]]'
every_check moved 1 "f_promise" module_moved '[.callers[] | [.caller, .calls[0].word, .calls[0].reason]] == [["good_steps", "shown", null], ["caller", "undecided", "construct"], ["good", "shown", null]]'
every_check own_answer 2 "f_promise" module_own_answer 'true'
grep -qF 'ctest_value_0 belongs to the runner' "$out/every_out/own_answer.log" || fail "own_answer: another reason" "$out/every_out/own_answer.log"
every_check own_header 2 "f_promise" module_own_header 'true'
grep -qF 'own_header.h is no header of the system' "$out/every_out/own_header.log" || fail "own_header: another reason" "$out/every_out/own_header.log"
every_check promise_marks 1 "marks_promise" module_two '[.callers[] | [.caller, .calls[0].word]] == [["good", "shown"], ["bad", "not-shown"]]'

kind_text() {
  "$clang_bin" --sysroot="$sysroot_dir" -E -std=c17 -I. "${@:3}" "$1" -o "$out/every_i/$2.i" 2> "$out/every_pp.log" || fail "preprocess $1 (kind)" "$out/every_pp.log"
}

kind_check() {
  local name="$1" rule="$2" promises="f_promise" sources="$1" base="$every_dir/$1"
  kind_text "$base.c" "$name"
  [ ! -e "${base}_promise.c" ] || { kind_text "${base}_promise.c" "${name}_promise" -DCTEST_PROMISE_PROVE; promises="${name}_promise"; }
  [ ! -e "${base}_other.c" ] || { kind_text "${base}_other.c" "${name}_other"; sources="$name ${name}_other"; }
  every_check "$name" 1 "$promises" "$sources" '([.callers[] | select(.caller | startswith("caller")) | .calls[]] | length > 0 and all(.word == "undecided" and .reason == "construct")) and ([.callers[] | select(.caller == "good") | .calls[]] | all(.word == "shown"))'
  sed -n 's/^promise: constructs: \(.*\)$/, \1,/p' "$out/every_out/$name.log" | grep -qF -- ", $rule," || fail "$name does not name the rule $rule" "$out/every_out/$name.log"
}

kinds="$(sed -n 's/^    REFUSE_\([A-Z_]*\)\( = 0\)\{0,1\},$/\1/p' promise/refusal.h)"
[ "$(grep -c '^    REFUSE_' promise/refusal.h)" -eq "$(($(wc -w <<< "$kinds") + 1))" ] || fail "a kind of refusal.h was not read"
for kind in $kinds; do
  rule="$(sed -n "s/^    \[REFUSE_$kind\] = {\"\([a-z-]*\)\".*/\1/p" promise/refusal.c)"
  [ -n "$rule" ] || fail "REFUSE_$kind has no rule in refusal.c"
  fixture="$every_dir/kind_${kind,,}"
  [ -e "$fixture.c" ] || fail "REFUSE_$kind has no fixture with a caller"
  for src in "$fixture.c" "$fixture"__*.c; do
    # A second source of a fixture is read with the first one.
    [ "${src%_other.c}" = "$src" ] || continue
    [ ! -e "$src" ] || kind_check "$(basename "$src" .c)" "$rule"
  done
done

echo "promise selftest: all $step steps passed"
