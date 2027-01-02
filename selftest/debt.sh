#!/usr/bin/env bash
# Self-test of tools/debt.sh (docs/debt.md) on selftest/debt_product, with the gate's programs and its pinned clang and sysroot from
# tools/buck2 (the cases are in docs/debt.md, "Tests"). Needs bash, jq and tools/buck2.
set -uo pipefail
export LC_ALL=C
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$root" || exit 1
scratch="$(mktemp -d)"
trap 'rm -rf "$scratch"' EXIT
step=0
fail() { echo "FAIL [$step]: $1" >&2; [ -n "${2:-}" ] && { echo "---- output ----" >&2; tail -n 40 "$2" >&2; }; exit 1; }
begin() { step=$((step + 1)); echo "[$step] $1"; CUR="$1"; }

begin "the programs, clang and the sysroot build"
tools/buck2 build //native:programs toolchains//:llvm toolchains//:sysroot --show-full-output > "$scratch/built" 2> "$scratch/build.log" ||
  fail "$CUR" "$scratch/build.log"
output() { awk -v target="$1" 'substr($1, length($1) - length(target) + 1) == target { print $2 }' "$scratch/built"; }
export RIGOR_GATE_DIR="$root" RIGOR_PROGRAMS RIGOR_CLANG RIGOR_SYSROOT
RIGOR_PROGRAMS=$(output //native:programs) RIGOR_CLANG=$(output toolchains//:llvm)/bin/clang-19 RIGOR_SYSROOT=$(output toolchains//:sysroot)
[ -x "$RIGOR_PROGRAMS/rigor" ] && [ -x "$RIGOR_CLANG" ] && [ -d "$RIGOR_SYSROOT/usr/include" ] || fail "$CUR: no outputs" "$scratch/built"

product="$scratch/product"
cp -r selftest/debt_product "$product"
debt() { (cd "$product" && "$root/tools/debt.sh" "$@") > "$scratch/out" 2>&1; echo $? > "$scratch/code"; }
lines() { grep -v '^count' "$scratch/out" | cut -f1,2,4 | sort | paste -sd'|' -; } # rule, module and name of each finding
code() { cat "$scratch/code"; }

begin "without a baseline every error finding is listed, counted, and the exit is 1; the baseline is written. The c_embed header of a
package outside the run is made (no unit-not-scanned), each c_embed's generated unit is read as its target (//shapes:banner and
//other:text), so the declarations of its header have their definition (no declaration-type-mismatch), and a test function of 26
lines is within the test table (no finding)"
debt --write-baseline "$scratch/base" shapes
[ "$(code)" = 1 ] || fail "$CUR: exit $(code)" "$scratch/out"
[ "$(lines)" = "$(printf '%s\t//shapes:%s\t%s|' fnptr-not-constant shapes shapes_any fnptr-not-constant shapes shapes_apply \
  function-length shapes shapes_total identifier-collision banner shapes_banner_of_the_shapes_lib \
  identifier-collision banner shapes_banner_of_the_shapes_lib_len identifier-collision shapes shapes_banner_of_the_shapes_lib \
  identifier-collision shapes shapes_banner_of_the_shapes_lib_len statement-count shapes shapes_total unchecked-narrowing-cast shapes '' |
  sed 's/|$//')" ] || fail "$CUR: $(lines)" "$scratch/out"
grep -qxF "count	function-length	1 findings, 1 beyond the baseline" "$scratch/out" || fail "$CUR: no count" "$scratch/out"
[ "$(wc -l < "$scratch/base")" = 9 ] || fail "$CUR: the baseline has $(wc -l < "$scratch/base") keys" "$scratch/base"

begin "under sh it stops and says to run it with bash"
(cd "$product" && sh "$root/tools/debt.sh" shapes) > "$scratch/out" 2>&1
echo $? > "$scratch/code"
[ "$(code)" = 2 ] || fail "$CUR: exit $(code)" "$scratch/out"
grep -q 'run it with bash' "$scratch/out" || fail "$CUR: no word of bash" "$scratch/out"

begin "with the baseline nothing is beyond it, in a new work directory (a generated header keeps its key)"
debt --baseline "$scratch/base" shapes
[ "$(code)" = 0 ] && [ -z "$(lines)" ] || fail "$CUR: exit $(code), $(lines)" "$scratch/out"

begin "--findings writes every finding, those of the baseline too, and changes neither the output nor the exit, also when it cannot write"
cp "$scratch/out" "$scratch/before"
debt --baseline "$scratch/base" --findings "$scratch/all.jsonl" shapes
[ "$(code)" = 0 ] && cmp -s "$scratch/before" "$scratch/out" || fail "$CUR: exit $(code)" "$scratch/out"
[ "$(jq -r 'select(.severity != "info") | .rule' "$scratch/all.jsonl" | wc -l)" = 9 ] || fail "$CUR: not the 9 findings" "$scratch/all.jsonl"
jq -e 'select(.rule == "function-length") | .file and .line and .function == "shapes_total"' "$scratch/all.jsonl" > /dev/null || fail "$CUR: no place" "$scratch/all.jsonl"
debt --baseline "$scratch/base" --findings "$scratch/no/such/all.jsonl" shapes
[ "$(code)" = 0 ] && [ "$(grep -v '^debt.sh: the findings could not be written' "$scratch/out")" = "$(cat "$scratch/before")" ] || fail "$CUR: exit $(code)" "$scratch/out"

begin "a function that moves down keeps its key"
{ printf '\n\n\n'; cat selftest/debt_product/shapes/shapes.c; } > "$product/shapes/shapes.c"
debt --baseline "$scratch/base" shapes
[ "$(code)" = 0 ] && [ -z "$(lines)" ] || fail "$CUR: exit $(code), $(lines)" "$scratch/out"

begin "a function that grows is beyond the baseline"
sed -i '0,/    total += first;/s//    total += first;\n    total += second;/' "$product/shapes/shapes.c"
debt --baseline "$scratch/base" shapes
[ "$(code)" = 1 ] || fail "$CUR: exit $(code)" "$scratch/out"
grep -q '^function-length.*shapes_total.*value=25$' "$scratch/out" || fail "$CUR: no grown value" "$scratch/out"

begin "a new long function is beyond the baseline, alone"
cp selftest/debt_product/shapes/shapes.c "$product/shapes/shapes.c"
{ printf '\nint32_t shapes_more(int32_t first);\n\nint32_t shapes_more(int32_t first) {\n    int32_t total = 0;\n'
  for _ in $(seq 1 20); do printf '    total += first;\n'; done
  printf '    return total;\n}\n'; } >> "$product/shapes/shapes.c"
debt --baseline "$scratch/base" shapes
[ "$(code)" = 1 ] || fail "$CUR: exit $(code)" "$scratch/out"
[ "$(lines)" = 'function-length	//shapes:shapes	shapes_more|statement-count	//shapes:shapes	shapes_more' ] || fail "$CUR: $(lines)" "$scratch/out"

begin "--info lists and counts the info findings of a rule; --without leaves a rule out"
cp selftest/debt_product/shapes/shapes.c "$product/shapes/shapes.c"
debt --baseline "$scratch/base" --info indirect-untyped-fallback --without statement-count shapes
[ "$(code)" = 0 ] || fail "$CUR: exit $(code): an info finding is no failure" "$scratch/out"
grep -q '^indirect-untyped-fallback		shapes/shapes.c:[0-9]*	shapes_any	{"reason":"an unprototyped or variadic function pointer type","site":"pointer"}$' "$scratch/out" ||
  fail "$CUR: no untyped call" "$scratch/out"
grep -qxF "count	indirect-untyped-fallback	1 findings, 1 beyond the baseline" "$scratch/out" || fail "$CUR: no count" "$scratch/out"
! grep -q 'statement-count' "$scratch/out" || fail "$CUR: statement-count is there" "$scratch/out"

begin "a key that comes more times than the baseline holds is beyond it: a second cast of the same kind in the same file"
cp selftest/debt_product/shapes/shapes.c "$product/shapes/shapes.c"
printf '\nuint8_t shapes_low_too(int32_t value);\n\nuint8_t shapes_low_too(int32_t value) {\n    return (uint8_t)value;\n}\n' >> "$product/shapes/shapes.c"
debt --baseline "$scratch/base" shapes
[ "$(code)" = 1 ] || fail "$CUR: exit $(code)" "$scratch/out"
[ "$(lines)" = "$(printf 'unchecked-narrowing-cast\t//shapes:shapes\t')" ] || fail "$CUR: $(lines)" "$scratch/out"
grep -qxF "count	unchecked-narrowing-cast	2 findings, 1 beyond the baseline" "$scratch/out" || fail "$CUR: no count" "$scratch/out"

begin "a source that does not scan is the error unit-not-scanned"
cp selftest/debt_product/shapes/shapes.c "$product/shapes/shapes.c"
printf 'int shapes_broken(void) {\n    return\n}\n' > "$product/shapes/broken.c"
sed -i 's/srcs = \["shapes.c"\]/srcs = ["shapes.c", "broken.c"]/' "$product/shapes/BUCK"
debt --baseline "$scratch/base" shapes
[ "$(code)" = 1 ] || fail "$CUR: exit $(code)" "$scratch/out"
grep -q '^unit-not-scanned	//shapes:shapes	shapes/broken.c:	' "$scratch/out" || fail "$CUR: no unit-not-scanned" "$scratch/out"

begin "a rule across targets sees every target, though each target is judged in a run of its own (--batch 1): one function defined in
two packages is a duplicate-definition"
cp selftest/debt_product/shapes/shapes.c "$product/shapes/shapes.c"
sed -i 's/srcs = \["shapes.c", "broken.c"\]/srcs = ["shapes.c"]/' "$product/shapes/BUCK"
rm -f "$product/shapes/broken.c"
twin='\nint32_t shapes_twin(int32_t value);\n\nint32_t shapes_twin(int32_t value) {\n    return value;\n}\n'
printf %b "$twin" >> "$product/shapes/shapes.c"
mkdir -p "$product/twin"
{ printf '#include <stdint.h>\n'; printf %b "$twin"; } > "$product/twin/twin.c"
printf 'load("@gate//rules:c.bzl", "c_library")\n\nc_library(name = "twin", srcs = ["twin.c"], headers = [])\n' > "$product/twin/BUCK"
debt --batch 1 shapes twin
[ "$(code)" = 1 ] || fail "$CUR: exit $(code)" "$scratch/out"
grep -q '^duplicate-definition	.*shapes_twin' "$scratch/out" || fail "$CUR: no duplicate-definition" "$scratch/out"
[ -z "$(grep -v '^count' "$scratch/out" | sort | uniq -d)" ] || fail "$CUR: a finding is listed twice" "$scratch/out"

begin "a c_shared is not measured, and the header of its NAME_bytes is made without a link: its reader scans, in this package and in another"
mkdir -p "$product/far"
sed 's/PART_READER/FAR_READER/;s/part_file_size/far_file_size/' "$product/part/reader.h" > "$product/far/reader.h"
sed 's/part_file_size/far_file_size/;s|"part/reader.h"|"far/reader.h"|' "$product/part/reader.c" > "$product/far/reader.c"
printf 'load("@gate//rules:c.bzl", "c_library")\n\nc_library(name = "reader", srcs = ["reader.c"], headers = ["reader.h"], deps = ["//part:answer_file_bytes"])\n' > "$product/far/BUCK"
for package in part far; do
  debt "$package"
  [ "$(code)" = 0 ] && [ -z "$(lines)" ] || fail "$CUR: $package: exit $(code), $(lines)" "$scratch/out"
done

begin "a c_shared with bytes = False makes no stand-in: a c_library may have the name NAME_bytes"
mkdir -p "$product/none"
printf '#include <stdint.h>\n\n__attribute__((warn_unused_result)) int32_t none_answer(void);\n' > "$product/none/none.h"
printf '#include "none/none.h"\n\nint32_t none_answer(void) {\n    return 1;\n}\n' > "$product/none/none.c"
printf 'load("@gate//rules:c.bzl", "c_library", "c_shared")\n\nc_library(name = "none_file_bytes", srcs = ["none.c"], headers = ["none.h"])\n\nc_shared(name = "none_file", deps = [":none_file_bytes"], symbol = "none_answer", max_bytes = 8192, bytes = False)\n' > "$product/none/BUCK"
debt none
[ "$(code)" = 0 ] && [ -z "$(lines)" ] || fail "$CUR: exit $(code), $(lines)" "$scratch/out"

begin "with --policy and --batch 1, a policy module is without facts only when no run has it: the module of another run is not"
printf '[module."//shapes:shapes"]\n\n[module."//twin:twin"]\n\n[module."//gone:gone"]\n' > "$scratch/policy.toml"
debt --batch 1 --policy "$scratch/policy.toml" shapes twin
[ "$(code)" = 1 ] || fail "$CUR: exit $(code)" "$scratch/out"
[ "$(grep -c '^policy-module-without-facts	' "$scratch/out")" = 1 ] || fail "$CUR: not one policy-module-without-facts" "$scratch/out"
grep -q '^policy-module-without-facts	//gone:gone	' "$scratch/out" || fail "$CUR: //gone:gone is not without facts" "$scratch/out"

# With --reuse the findings and the exit are those of a run without it, and as many scans are taken as named.
restored() { rm -rf "$product"; cp -r selftest/debt_product "$product"; }
reused() { # reused TAKEN: a run that reuses $scratch/first against a run that scans everything
  local plain
  rm -rf "$scratch/second"
  debt --findings "$scratch/plain.jsonl" shapes; plain=$(code)
  cp "$scratch/out" "$scratch/plain"
  debt --findings "$scratch/reused.jsonl" --work "$scratch/second" --reuse "$scratch/first" shapes
  grep -qF "debt_reuse.sh: $1 of 4 scans are those of" "$scratch/out" || fail "$CUR: not $1 of 4 scans" "$scratch/out"
  cmp -s "$scratch/plain.jsonl" "$scratch/reused.jsonl" && [ "$(code)" = "$plain" ] && [ "$(grep -v '^debt_reuse' "$scratch/out")" = "$(cat "$scratch/plain")" ] ||
    fail "$CUR: other findings, exit $(code) and not $plain" "$scratch/out"
}

begin "--reuse: over the same product no source is scanned again, and the findings are the same"
restored
debt --work "$scratch/first" shapes
[ "$(wc -l < "$scratch/first/units.tsv")" = 4 ] || fail "$CUR: other units" "$scratch/first/units.tsv"
reused 4

begin "--reuse: a source that changed is scanned again, alone"
printf '\nuint8_t shapes_low_too(int32_t value);\n\nuint8_t shapes_low_too(int32_t value) {\n    return (uint8_t)value;\n}\n' >> "$product/shapes/shapes.c"
reused 3

begin "--reuse: a header that changed is read again by every source that includes it"
restored
sed -i 's/^size_t shapes_text_size(void);$/&\nstruct shapes_plain { int count; };/' "$product/shapes/shapes.h"
reused 2

begin "--reuse: a new file that an #include finds in the place of the old one is read, though no old file changed"
restored
mkdir -p "$product/shapes/shapes"
sed 's/^size_t shapes_text_size(void);$/&\nstruct shapes_hidden { int count; };/' "$product/shapes/shapes.h" > "$product/shapes/shapes/shapes.h"
reused 2

begin "--reuse: the text of a c_embed that changed is scanned again as its generated source"
restored
printf 'another text\n' > "$product/shapes/banner.txt"
reused 3

begin "--reuse: a new file with the name of a system header, or another cell, and every source is scanned"
restored
mkdir -p "$product/extra"
printf '/* nothing */\n' > "$product/extra/stdint.h"
debt --work "$scratch/second" --reuse "$scratch/first" shapes
grep -q 'has the name of a header outside the product: every source is scanned' "$scratch/out" || fail "$CUR: the name is not seen" "$scratch/out"
restored
debt --cell another --work "$scratch/second" --reuse "$scratch/first" shapes
grep -q 'another scanner, compiler or header set: every source is scanned' "$scratch/out" || fail "$CUR: the cell is not seen" "$scratch/out"

begin "--reuse: a source that did not scan is scanned again"
printf 'int shapes_broken(void) {\n    return\n}\n' > "$product/shapes/broken.c"
sed -i 's/srcs = \["shapes.c"\]/srcs = ["shapes.c", "broken.c"]/' "$product/shapes/BUCK"
rm -rf "$scratch/first" "$scratch/second"
debt --work "$scratch/first" shapes
debt --work "$scratch/second" --reuse "$scratch/first" shapes
grep -qF "debt_reuse.sh: 4 of 5 scans are those of" "$scratch/out" || fail "$CUR: not 4 of 5 scans" "$scratch/out"
grep -q '^unit-not-scanned	//shapes:shapes	shapes/broken.c:	' "$scratch/out" || fail "$CUR: no unit-not-scanned" "$scratch/out"

begin "a cast in a helper of rt/conv.h is the gate's: only the cast that the product wrote is a finding"
restored
for cell in debt_product gate; do
  debt --cell "$cell" low
  [ "$(code)" = 1 ] || fail "$CUR: exit $(code) in the cell $cell" "$scratch/out"
  [ "$(grep -c '^unchecked-narrowing-cast' "$scratch/out")" = 1 ] || fail "$CUR: $(lines) in the cell $cell" "$scratch/out"
  grep -q '^unchecked-narrowing-cast	//low:low	low/low.c:' "$scratch/out" || fail "$CUR: not the cast of low.c in the cell $cell" "$scratch/out"
done

begin "rt/conv.h compiles with the warnings on where the largest 8 and 16 bit numbers are unsigned constants, as in the C library of wasm32"
printf '#include <stdint.h>\n#undef UINT8_MAX\n#undef UINT16_MAX\n#define UINT8_MAX 255u\n#define UINT16_MAX 65535u\n#include "rt/conv.h"\n' > "$scratch/limits.c"
"$RIGOR_CLANG" --target=x86_64-unknown-linux-gnu --sysroot="$RIGOR_SYSROOT" -std=c17 -fsyntax-only -Wall -Wextra -Werror -I "$root" "$scratch/limits.c" \
  > "$scratch/out" 2>&1 || fail "$CUR: does not compile" "$scratch/out"

begin "--reuse: a header of the gate is no file of a scan, and a file of the product whose path ends like one is never taken for it"
rm -rf "$scratch/first" "$scratch/second"
debt --work "$scratch/first" low
debt --work "$scratch/second" --reuse "$scratch/first" low
grep -qF "debt_reuse.sh: 1 of 1 scans are those of" "$scratch/out" || fail "$CUR: not 1 of 1 scans" "$scratch/out"
mkdir -p "$product/other/rt"
cp "$root/rt/conv.h" "$product/other/rt/conv.h"
rm -rf "$scratch/first" "$scratch/second"
debt --work "$scratch/first" low
debt --work "$scratch/second" --reuse "$scratch/first" low
grep -qF "debt_reuse.sh: 0 of 1 scans are those of" "$scratch/out" || fail "$CUR: taken" "$scratch/out"

begin "a loop over a list that a function without a body in the product fills: the files of a dependency that call it are read too, and a
callback that the policy lists for another file of that dependency does not stop the judge"
restored
mkdir -p "$product/feed" "$product/store"
printf '#pragma once\nint store_each(int (*step)(int at), int top);\nint store_wait(int from);\n' > "$product/store/store.h"
printf '#include "store/store.h"\n\nint store_each(int (*step)(int at), int top) {\n    int sum = 0;\n    for (int at = 0; at < top; at++) {\n        sum += step(at);\n    }\n    return sum;\n}\n' \
  > "$product/store/each.c"
printf '#include "store/store.h"\n\n#include <poll.h>\n\nint store_wait(int from) {\n    struct pollfd one = {from, POLLIN, 0};\n    return poll(&one, 1, 0);\n}\n' > "$product/store/wait.c"
echo 'c_library(name = "store", srcs = ["each.c", "wait.c"], headers = ["store.h"])' > "$product/store/BUCK"
printf '#include "store/store.h"\n\n#include <poll.h>\n\nint feed_ready(void);\n\nint feed_ready(void) {\n    struct pollfd both[2] = {{0, POLLIN, 0}, {1, POLLIN, 0}};\n    int ready = 0;\n    int count = poll(both, 2, 0);\n    for (int at = 0; at < count; at++) {\n        ready += both[at].revents;\n    }\n    return ready + store_wait(0);\n}\n' \
  > "$product/feed/feed.c"
echo 'c_library(name = "feed", srcs = ["feed.c"], headers = [], deps = ["//store:store"])' > "$product/feed/BUCK"
printf '[global]\ndeny = []\n[module."//store:store"]\nallow = []\ncallbacks = ["store_each:step"]\n' > "$scratch/policy.toml"
rm -rf "$scratch/first"
debt --policy "$scratch/policy.toml" --work "$scratch/first" feed
[ "$(code)" = 1 ] || fail "$CUR: exit $(code)" "$scratch/out"
[ "$(cut -f1,3 "$scratch/first/near/targets.tsv")" = "$(printf "//store:store\tstore/wait.c")" ] || fail "$CUR: not that one file of the dependency" "$scratch/out"
grep -q '^count-not-shown	//feed:feed	feed/feed.c:10	' "$scratch/out" || fail "$CUR: the loop is not judged" "$scratch/out"

begin "platform-asserts-missing: a library outside the run may read rt/platform.h, so the binary is no error, only information, also behind a
measured library; with the whole closure in the run it is an error when no file reads the header, and nothing when one does"
restored
mkdir -p "$product/ends/kit" "$product/floor"
printf 'int main(void) {\n    return 0;\n}\n' > "$product/ends/main.c"
printf 'load("@gate//rules:c.bzl", "c_binary")\n\nc_binary(name = "ends", srcs = ["main.c"], deps = ["//ends/kit:kit"])\nc_binary(name = "alone", srcs = ["main.c"], deps = [])\n' > "$product/ends/BUCK"
printf 'int kit_one(void);\n\nint kit_one(void) {\n    return 1;\n}\n' > "$product/ends/kit/kit.c"
echo 'c_library(name = "kit", srcs = ["kit.c"], headers = [], deps = ["//floor:floor"])' > "$product/ends/kit/BUCK"
printf '#include "rt/platform.h"\n\nint floor_one(void);\n\nint floor_one(void) {\n    return 1;\n}\n' > "$product/floor/floor.c"
echo 'c_library(name = "floor", srcs = ["floor.c"], headers = [], deps = ["gate//rt:require"])' > "$product/floor/BUCK"
asserts() { grep "^platform-asserts-missing	//ends:$1	" "$scratch/out" | wc -l; }
debt ends
[ "$(asserts ends)$(asserts alone)" = 01 ] || fail "$CUR: outside the run: $(asserts ends), alone: $(asserts alone)" "$scratch/out"
debt --info platform-asserts-missing ends
[ "$(asserts ends)" = 1 ] && grep -q '"why":"a dependency is outside the run"' "$scratch/out" || fail "$CUR: no information" "$scratch/out"
debt ends floor
[ "$(asserts ends)$(asserts alone)" = 01 ] || fail "$CUR: the header is read: $(asserts ends)" "$scratch/out"
sed -i 1d "$product/floor/floor.c"
debt ends floor
[ "$(asserts ends)$(asserts alone)" = 11 ] || fail "$CUR: no file reads the header: $(asserts ends)" "$scratch/out"
debt ends
[ "$(asserts ends)$(asserts alone)" = 01 ] || fail "$CUR: undecided again: $(asserts ends)" "$scratch/out"

begin "a package with headers alone has nothing to scan: no finding, also with --work and --reuse"
restored
mkdir -p "$product/heads"
printf '#pragma once\nint heads_one(void);\n' > "$product/heads/heads.h"
echo 'c_library(name = "heads", headers = ["heads.h"])' > "$product/heads/BUCK"
rm -rf "$scratch/first" "$scratch/second"
debt --work "$scratch/first" heads
[ "$(code)" = 0 ] && [ -z "$(lines)" ] || fail "$CUR: exit $(code), $(lines)" "$scratch/out"
debt --work "$scratch/second" --reuse "$scratch/first" heads
[ "$(code)" = 0 ] && [ "$(lines)" = "debt_reuse.sh: 0 of 0 scans are those of $scratch/first" ] || fail "$CUR: exit $(code) with --reuse, $(lines)" "$scratch/out"

begin "the findings are the same whatever the number of jobs"
restored
debt --jobs 1 --batch 1 --findings "$scratch/plain.jsonl" shapes other
debt --jobs 8 --batch 1 --findings "$scratch/reused.jsonl" shapes other
cmp -s "$scratch/plain.jsonl" "$scratch/reused.jsonl" || fail "$CUR: other findings" "$scratch/out"

begin "with house_rules in --policy, comment, macro-in-source, short-name and typedef-without-tag findings are reported for handwritten sources and not for generated units"
restored
printf '\n// a note\n#define DEBT_TMP 1\ntypedef struct { int val; } debt_untagged;\nint debt_short(int ab);\nint debt_short(int ab) { return ab; }\n' >> "$product/shapes/shapes.c"
printf '[global]\nhouse_rules = ["shapes"]\n' > "$scratch/house.toml"
debt --policy "$scratch/house.toml" shapes
[ "$(code)" = 1 ] || fail "$CUR: exit $(code)" "$scratch/out"
for rule in comment macro-in-source short-name typedef-without-tag; do
  grep -q "^$rule	//shapes:shapes	shapes/shapes.c:" "$scratch/out" || fail "$CUR: no $rule" "$scratch/out"
done
! grep -qE '^(comment|macro-in-source|short-name|typedef-without-tag)	//shapes:banner	' "$scratch/out" || fail "$CUR: generated unit judged for house rules" "$scratch/out"

echo "ALL CHECKS PASSED ($step)"
