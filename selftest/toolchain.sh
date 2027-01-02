#!/usr/bin/env bash
# Self-test of the hermetic C toolchain. Runs every acceptance check, stops at the first
# failure and names it. Needs only bash, jq and tools/buck2.
set -uo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$root"
parts=2
. selftest/part.sh "$@"
B=(tools/buck2)
PLAT=toolchains//:linux_
scratch="selftest/scratch"
out="$(mktemp -d)"
cleanup() { rm -rf "$scratch" "selftest/scratch_x11" "$out"; }
trap cleanup EXIT

step=0
fail() { echo "FAIL [$step]: $1" >&2; [ -n "${2:-}" ] && { echo "---- output ----" >&2; tail -n 40 "$2" >&2; }; exit 1; }
begin() { step=$((step + 1)); echo "[$step] $1"; CUR="$1"; }
strip_ansi() { sed 's/\x1b\[[0-9;]*m//g'; }
# run <logfile> <args...>: runs buck2, stores ANSI-stripped combined output, returns buck2's status
run() { local log="$1"; shift; "${B[@]}" "$@" 2>&1 | strip_ansi > "$log"; return "${PIPESTATUS[0]}"; }
must_pass() { local log="$out/$step.log"; run "$log" "$@" || fail "$CUR: buck2 $* failed" "$log"; }
must_fail_with() { # <regex> <args...>
  local re="$1"; shift; local log="$out/$step.log"
  if run "$log" "$@"; then fail "$CUR: buck2 $* unexpectedly succeeded" "$log"; fi
  grep -Eq "$re" "$log" || fail "$CUR: failed, but not for the right reason (wanted /$re/)" "$log"
}

if in_part 1; then # part 1: every step but the last (hello, flags, sanitizers, fuzz, X11, trees, RE, hermetic, C actions, warm, wasm32)
begin "every package loads, and every label that it, a rule or a toolchain names exists"
packages="$(git ls-files '*BUCK' ':!canaries' ':!selftest' ':!toolchains' ':!native/tests/oracle/judges' | sed 's#^#//#; s#/\?BUCK$#:#')"
[ "$(wc -l <<< "$packages")" -gt 15 ] || fail "$CUR: these are not all packages: $packages"
for platform in linux_release linux_san linux_cov linux_fuzz linux_msan linux_tsan android_release; do
  must_pass cquery --target-platforms "toolchains//:$platform" "deps(set($(tr '\n' ' ' <<< "$packages")toolchains//:))"
done
git ls-files '*.bzl' toolchains/BUCK ':!selftest' ':!canaries' | xargs -d '\n' sed 's/#.*//' \
  | grep -oE '(toolchains//|gate//[a-z_/]*|prelude//(cpu|os)/constraints):[A-Za-z0-9_.+-]+' | grep -v '\.bzl$' | sort -u > "$out/labels"
[ "$(wc -l < "$out/labels")" -gt 40 ] || fail "$CUR: these are not all labels" "$out/labels"
mapfile -t labels < "$out/labels"
must_pass targets "${labels[@]}"

begin "hello builds on RE (release)"
must_pass build //examples/hello:hello

begin "hello tests pass: release"
must_pass test //examples/hello/...
begin "hello tests pass: san"
must_pass test --target-platforms ${PLAT}san //examples/hello/...
begin "hello tests pass: cov"
must_pass test --target-platforms ${PLAT}cov //examples/hello/...

begin "coverage report from the fetched llvm-cov / llvm-profdata (line, branch, MC/DC)"
log="$out/$step.log"
run "$log" build --target-platforms ${PLAT}cov //examples/hello:hello_test_coverage --show-output || fail "$CUR" "$log"
rep="$(awk '/hello_test_coverage/ && /buck-out/ {print $2}' "$log" | tail -1)"
[ -f "$rep" ] || fail "$CUR: no report file" "$log"
grep -q "MC/DC" "$rep" && grep -q "Branches" "$rep" && grep -Eq "^(examples/hello/)?hello\.c +[0-9]+ +0 +100\.00%" "$rep" || fail "$CUR: report lacks expected content: $(cat "$rep")"
grep -q "MC/DC" "$(dirname "$rep")/detail.txt" || true

begin "sealed flags: bad/warn fails to build for -Werror (unused variable)"
must_fail_with "unused variable.*-Werror|-Werror.*unused variable" build //examples/bad/warn:warn

begin "sealed flags: warn also fails in every mode"
for m in release san cov fuzz; do
  must_fail_with "unused variable" build --target-platforms ${PLAT}$m //examples/bad/warn:warn
done

begin "san: bad/ubsan fails with an UndefinedBehaviorSanitizer report"
must_fail_with "runtime error: signed integer overflow" test --target-platforms ${PLAT}san //examples/bad/ubsan:ubsan
begin "san: bad/asan fails with heap-buffer-overflow"
must_fail_with "AddressSanitizer: heap-buffer-overflow" test --target-platforms ${PLAT}san //examples/bad/asan:asan
begin "san: bad/leak fails with LeakSanitizer"
must_fail_with "LeakSanitizer: detected memory leaks" test --target-platforms ${PLAT}san //examples/bad/leak:leak
begin "san: bad/flex fails with an index past a one-element array at the end of a struct (-fstrict-flex-arrays=3, #438)"
must_fail_with "runtime error: index 2 out of bounds for type .(const )?uint8_t\\[1\\]." test --target-platforms ${PLAT}san //examples/bad/flex:flex
begin "fuzz: bad/flexfuzz finds its read past a one-element array at the end of a struct (-fstrict-flex-arrays=3, #438)"
must_fail_with "runtime error: index [1-3] out of bounds for type .uint8_t\\[1\\]." test --target-platforms ${PLAT}fuzz //examples/bad/flexfuzz:flexfuzz

begin "fuzz: fuzzme finds its planted crash with -seed=1 -runs=200000 (3 times, same crash)"
sums=""
for i in 1 2 3; do
  log="$out/fuzz$i.log"
  if run "$log" test --target-platforms ${PLAT}fuzz //examples/bad/fuzzme:fuzzme; then fail "$CUR: fuzzme did not fail" "$log"; fi
  grep -q "fuzz: -seed=1 -runs=200000 verdict: fail" "$log" || fail "$CUR: seed/runs not reported" "$log"
  grep -q "AddressSanitizer: heap-buffer-overflow" "$log" || fail "$CUR: wrong crash kind" "$log"
  grep -q "reproducer: crash-" "$log" || fail "$CUR: no crash artifact named in the report" "$log"
  grep -Eq "in LLVMFuzzerTestOneInput examples/bad/fuzzme/fuzzme\.c:[0-9]+" "$log" || fail "$CUR: crash not symbolized" "$log"
  sums="$sums $(grep -o 'crash-[0-9a-f]*' "$log" | head -1)"
done
[ "$(echo $sums | tr ' ' '\n' | sort -u | wc -l)" = 1 ] || fail "$CUR: crash input differs between runs:$sums"

begin "sealed flags: macros reject every flag argument"
mkdir -p "$scratch"
for macro in c_library c_binary c_test c_fuzz; do
  for kw in compiler_flags preprocessor_flags linker_flags copts cflags exported_linker_flags exported_preprocessor_flags; do
    cat > "$scratch/BUCK" <<BUCK
load("@gate//rules:c.bzl", "$macro")
$macro(name = "x", srcs = ["x.c"], $kw = ["-Wno-error"])
BUCK
    log="$out/neg.log"
    if run "$log" build //selftest/scratch:x; then fail "$CUR: $macro accepted $kw" "$log"; fi
    grep -Eq "$kw" "$log" && grep -Eq "[Ee]xtra named|unexpected|no parameter" "$log" || fail "$CUR: $macro/$kw rejected for the wrong reason" "$log"
  done
done
rm -rf "$scratch"

begin "sealed flags: srcs/headers cannot carry per-file flags (tuple src, non-.c src, dict or non-.h headers)"
mkdir -p "$scratch"
reject() { # <regex> <macro-call-args>
  local re="$1" macro="$2" args="$3" log="$out/rej.log"
  printf 'load("@gate//rules:c.bzl", "%s")\n%s(name = "x", %s)\n' "$macro" "$macro" "$args" > "$scratch/BUCK"
  if run "$log" build //selftest/scratch:x; then fail "$CUR: $macro($args) was accepted" "$log"; fi
  grep -Eq "$re" "$log" || fail "$CUR: $macro($args) rejected for the wrong reason (wanted /$re/)" "$log"
}
for macro in c_library c_binary c_test c_fuzz; do
  reject "entries must be plain strings, got tuple" "$macro" 'srcs = [("a.c", ["-Wno-error"])]'
  reject "entries must be plain strings, got list" "$macro" 'srcs = [["a.c", "-Wno-error"]]'
  reject "must be plain file names ending in .c" "$macro" 'srcs = ["a.cpp"]'
  reject "must be plain file names ending in .c" "$macro" 'srcs = ["//other:gen"]'
  reject "must be a list of plain file names, got dict" "$macro" 'srcs = {"a.c": ["-Wno-error"]}'
done
reject "must be a list of plain file names, got dict" c_library 'srcs = ["a.c"], headers = {"a.h": "a.h"}'
reject "entries must be plain strings, got tuple" c_library 'srcs = ["a.c"], headers = [("a.h", ["-Wno-error"])]'
reject "must be plain file names ending in .h" c_library 'srcs = ["a.c"], headers = ["a.hpp"]'
rm -rf "$scratch"

begin "X11 from the pinned sysroot (T117): system_libs = [\"X11\"] links libX11 and a test calls XOpenDisplay(\":99999\") in release and san"
xs="selftest/scratch_x11"
mkdir -p "$xs/ok" "$xs/bare"
cp selftest/x11_product/xlink.h selftest/x11_product/xlink.c selftest/x11_product/xlink_test.c "$xs/ok/"
cp selftest/x11_product/xlink.h selftest/x11_product/xlink.c selftest/x11_product/xlink_test.c "$xs/bare/"
sed -i 's|scratch_x11/ok|scratch_x11/bare|' "$xs/bare/xlink_test.c"
cat > "$xs/ok/BUCK" <<'BUCK'
load("@gate//rules:c.bzl", "c_library", "c_test")
c_library(name = "xlink", srcs = ["xlink.c"], headers = ["xlink.h"], system_libs = ["X11"])
c_test(name = "xlink_test", srcs = ["xlink_test.c"], deps = [":xlink"])
BUCK
cat > "$xs/bare/BUCK" <<'BUCK'
load("@gate//rules:c.bzl", "c_library", "c_test")
c_library(name = "xlink", srcs = ["xlink.c"], headers = ["xlink.h"])
c_test(name = "xlink_test", srcs = ["xlink_test.c"], deps = [":xlink"])
BUCK
for m in release san; do
  must_pass build --target-platforms ${PLAT}$m //selftest/scratch_x11/ok:xlink_test_results --show-output
  res="$(awk '/xlink_test_results/ && /buck-out/ {print $2}' "$out/$step.log" | tail -1)"
  [ -f "$res" ] || fail "$CUR: no results file ($m)" "$out/$step.log"
  bash selftest/tool.sh passed "$res" x11/keysym x11/no_display || fail "$CUR: results are not two passing tests ($m)"
  echo "  $m: x11/no_display and x11/keysym pass"
done

begin "X11 is opt-in: the same code without system_libs does not link (undefined XOpenDisplay), in release and san"
for m in release san; do
  must_fail_with "undefined symbol: XOpenDisplay" build --target-platforms ${PLAT}$m //selftest/scratch_x11/bare:xlink_test
  echo "  $m: bare link fails on XOpenDisplay"
done
rm -rf "$xs"

begin "NDK and SDK trees (T-G1, T-G3): the pinned trees verify against their manifests uncached; a tree that differs in one byte makes the grader's verifier fail (ndk, build-tools, jdk each)"
# plant GATE TREE MEMBER: in this checkout the verifier expects another sha256 for the first file of TREE that ends in MEMBER, as if the action
# cache had answered with a changed tree. (A changed TREE.manifest itself already fails the unpacking.) Prints the file's path.
plant() {
  local dir="$1/toolchains" path
  path="$(sed -n "s|^[0-9a-f]\{64\}  \(.*$3\)\$|\1|p" "$dir/$2.manifest" | sed -n 1p)"
  [ -n "$path" ] && mkdir "$dir/planted" || return 1
  awk -v path="$path" '/^[0-9a-f]{64}  / && substr($0, 67) == path { $0 = (/^0/ ? "1" : "0") substr($0, 2) } { print }' "$dir/$2.manifest" > "$dir/planted/$2.manifest"
  sed -i "s|manifest = t + \".manifest\"|manifest = (\"planted/\" if t == \"$2\" else \"\") + t + \".manifest\"|" "$dir/BUCK"
  git -C "$1" add toolchains && git -C "$1" -c user.name=selftest -c user.email=selftest@invalid commit -q -m "selftest: another $2 tree" && echo "$path"
}
trees=(llvm sysroot ndk android_build_tools android_platform jdk)
copy_gate() { # copy_gate <dir>: the gate's commit in a checkout of its own, whose daemon has compared nothing yet, with the tree tars that
  # GitHub's cache restored here (toolchains/prefetched), as this checkout has them
  { git init -q -b copy "$1" && git -C "$1" fetch -q --no-tags "$root" HEAD && git -C "$1" reset -q --hard FETCH_HEAD; } || fail "$CUR: copy of the gate commit"
  [ ! -d toolchains/prefetched ] || cp -R toolchains/prefetched "$1/toolchains/" || fail "$CUR: copy of the restored trees"
}
drop_copy() { (cd "$1" && bash tools/buck2 kill > /dev/null 2>&1); rm -rf "${1:?}"; }
verify() { # verify <checkout> <log>: as a grade does it. The trees may come from the cache, what compares them with their manifests may not
  local refs=("${trees[@]/%/_ref}") checks=("${trees[@]/%/_verified}")
  (cd "$1" && bash tools/buck2 build --target-platforms ${PLAT}release --materializations none "${refs[@]/#/toolchains//:}") > "$2" 2>&1 || fail "$CUR: cannot fetch the trees" "$2"
  (cd "$1" && bash tools/buck2 build --target-platforms ${PLAT}release --materializations none --no-remote-cache "${checks[@]/#/toolchains//:}") 2>&1 | strip_ansi > "$2"
  [ "${PIPESTATUS[0]}" = 0 ] || return 1
  (cd "$1" && bash tools/buck2 log what-ran) 2>&1 | strip_ansi > "$out/ran"
  local tree
  for tree in "${trees[@]}"; do
    awk -F '\t' -v what="(verify_tree ${tree}_verified)" 'index($2, what) { ran++; on_re += $3 ~ /^re\(/ } END { exit !(ran == 1 && on_re == 1) }' "$out/ran" ||
      fail "$CUR: no worker compared the tree $tree with its manifest" "$out/ran"
  done
}
must_pass build --no-remote-cache toolchains//:ndk_verified toolchains//:android_build_tools_verified toolchains//:android_platform_verified toolchains//:jdk_verified
for entry in "ndk|/bin/clang-21" "android_build_tools|/aapt2" "jdk|/bin/java"; do
tree="${entry%%|*}"; member="${entry#*|}"
flip="$out/flip-$tree"
copy_gate "$flip"
flipped="$(plant "$flip" "$tree" "$member")" || fail "$CUR: plant"
verify "$flip" "$out/flip-$tree.log" && fail "$CUR: a changed $tree tree was accepted" "$out/flip-$tree.log"
grep -q "(verify_tree ${tree}_verified)" "$out/flip-$tree.log" && grep -Fq "the tree is not the one of toolchains/planted/$tree.manifest:" "$out/flip-$tree.log" && grep -Fxq "changed: $flipped" "$out/flip-$tree.log" \
  && [ "$(grep -o '(verify_tree [a-z_]*)' "$out/flip-$tree.log" | sort -u | wc -l)" = 1 ] || fail "$CUR: the changed $tree tree was not refused as expected" "$out/flip-$tree.log"
echo "FAILS as wanted: toolchains/$tree.manifest, changed: $flipped"
drop_copy "$flip"
done
copy_gate "$out/clean"
verify "$out/clean" "$out/verified.log" || fail "$CUR: the committed manifests do not verify" "$out/verified.log"
echo "the committed manifests (${trees[*]}) verify"
drop_copy "$out/clean"

begin "a tree that is not the one of its manifest fails the action that unpacks it"
us="$root/selftest/scratch_unpack"; mkdir -p "$us"
cp toolchains/unpack.sh toolchains/tree_manifest.sh "$us/" && cp toolchains/android_platform.manifest "$us/same.manifest"
sed 's|^[0-9a-f]\{64\}\(  android-35/source.properties\)$|0000000000000000000000000000000000000000000000000000000000000000\1|' "$us/same.manifest" > "$us/other.manifest"
cat > "$us/BUCK" <<'BUCK'
load("@toolchains//:fetch.bzl", "fetched_zip_tree")
[
    fetched_zip_tree(
        name = name,
        url = "https://dl.google.com/android/repository/platform-35_r02.zip",
        sha256 = "0988cacad01b38a18a47bac14a0695f246bc76c1b06c0eeb8eb0dc825ab0c8e0",
        size_bytes = 64273788,
        manifest = manifest,
        members = members,
        tree_manifest = "tree_manifest.sh",
        unpack = "unpack.sh",
    )
    for name, manifest, members in [
        ("same", "same.manifest", ["android-35/android.jar", "android-35/source.properties"]),
        ("other", "other.manifest", ["android-35/android.jar", "android-35/source.properties"]),
        ("fewer", "same.manifest", ["android-35/source.properties"]),
        ("more", "same.manifest", ["android-35/android.jar", "android-35/source.properties", "android-35/build.prop"]),
        ("none", "same.manifest", ["android-35/android.jar", "android-35/source.properties", "android-35/gone"]),
    ]
]
BUCK
must_pass build //selftest/scratch_unpack:same
must_fail_with "^changed: android-35/source.properties$" build //selftest/scratch_unpack:other
must_fail_with "^missing: android-35/android.jar$" build //selftest/scratch_unpack:fewer
must_fail_with "^extra: android-35/build.prop$" build //selftest/scratch_unpack:more
must_fail_with "filename not matched: +android-35/gone" build //selftest/scratch_unpack:none
echo "  another byte, a missing file, an extra file and a member that is not there: each refused"

begin "a restored tree (a tar in prefetched/, as GitHub's cache restores them) enters the build only through the action that compares it with its manifest"
run "$out/same.log" build //selftest/scratch_unpack:same --materializations all --show-full-output || fail "$CUR: the tree to restore" "$out/same.log"
tree="$(sed -n 's|^root//selftest/scratch_unpack:same \(/.*\)$|\1|p' "$out/same.log")"
[ -d "$tree" ] || fail "$CUR: no tree in the output" "$out/same.log"
tar -cf "$us/good.tar" -C "$tree" . && cp -R "$tree" "$out/flipped" && chmod -R u+w "$out/flipped" || fail "$CUR: tar of the tree"
byte="$(head -c 1 "$out/flipped/android-35/source.properties")"
if [ "$byte" = X ]; then byte=Y; else byte=X; fi
printf %s "$byte" | dd of="$out/flipped/android-35/source.properties" bs=1 seek=0 conv=notrunc 2> /dev/null && tar -cf "$us/flipped.tar" -C "$out/flipped" . \
  || fail "$CUR: tar of the changed tree"
cat >> "$us/BUCK" <<'BUCK'
[
    fetched_zip_tree(
        name = name,
        url = "https://dl.google.com/android/repository/platform-35_r02.zip",
        sha256 = "0988cacad01b38a18a47bac14a0695f246bc76c1b06c0eeb8eb0dc825ab0c8e0",
        size_bytes = 64273788,
        manifest = "same.manifest",
        members = ["android-35/android.jar", "android-35/source.properties"],
        prefetched = prefetched,
        tree_manifest = "tree_manifest.sh",
        unpack = "unpack.sh",
    )
    for name, prefetched in [("restored", "good.tar"), ("flipped", "flipped.tar")]
]
BUCK
must_pass build //selftest/scratch_unpack:restored
"${B[@]}" log what-ran 2> /dev/null | strip_ansi > "$out/restored.ran"
grep -qF "(restored_tree restored)" "$out/restored.ran" && ! grep -qF "(fetched_tree restored)" "$out/restored.ran" \
  || fail "$CUR: the restored tree did not come from the action that unpacks the tar" "$out/restored.ran"
must_fail_with "^changed: android-35/source.properties$" build //selftest/scratch_unpack:flipped
echo "  the restored tar unpacks and compares; the same tar with one changed byte is refused"
rm -rf "$us"

begin "hardened release profile (T139): automatic variables start zeroed; an array overrun is NOT trapped"
mkdir -p "$scratch"
cat > "$scratch/BUCK" <<'BUCK'
load("@gate//rules:c.bzl", "c_test")
c_test(name = "hx", srcs = ["hx.c"])
BUCK
cat > "$scratch/hx.c" <<'C'
#include <stddef.h>
#include <string.h>
#include "ctest/ctest.h"

static volatile size_t g_idx = 4;
struct box { int a[4]; int b; };

/* An index that is one past a fixed array inside a struct: written through, it lands in the neighbour. */
__attribute__((noinline)) static void t_overrun(ctest_t *t) {
    struct box s;
    s.b = 0;
    memset(s.a, 0, sizeof s.a);
    s.a[g_idx] = 7;
    CHECK_EQ_I64(t, s.b, 0);
}

__attribute__((noinline)) static void dirty(void) {
    unsigned char junk[256];
    size_t i;
    for (i = 0; i < sizeof junk; i++) { junk[i] = 0xA5; }
    __asm__ volatile("" : : "r"(junk) : "memory");
}
__attribute__((noinline)) static void leave(unsigned char *p) { __asm__ volatile("" : : "r"(p) : "memory"); }
__attribute__((noinline)) static long sum_uninit(void) {
    unsigned char buf[256];
    long s = 0;
    size_t i;
    leave(buf);
    for (i = 0; i < sizeof buf; i++) { s += buf[i]; }
    return s;
}
/* Reads an automatic array nobody wrote, right after a call left 0xA5 on that part of the stack. */
static void t_uninit(ctest_t *t) { dirty(); CHECK_EQ_I64(t, sum_uninit(), 0); }

CTEST_SUITE("hx", { "overrun", t_overrun }, { "uninit", t_uninit })
C
log="$out/$step.log"
run "$log" build //selftest/scratch:hx_results --show-output || fail "$CUR: build failed" "$log"
res="$(awk '/hx_results/ && /buck-out/ {print $2}' "$log" | tail -1)"
[ -f "$res" ] || fail "$CUR: no results file" "$log"
# -ftrivial-auto-var-init=zero makes `uninit` pass. Not covered: -fsanitize=bounds is not in the release profile (docs/toolchain.md), so the write of
# `overrun` lands in the neighbour
bash selftest/tool.sh tests 'keys == ["hx/overrun", "hx/uninit"] and .["hx/uninit"].status == "pass"
  and (.["hx/overrun"] | .status == "fail" and (.reason | contains("s.b") and (contains("signal") | not)))' "$res" || fail "$CUR: results are not the expected two" "$res"
rm -rf "$scratch"

begin "remote: compile, link and test all execute on RE (fresh, uncached sources)"
mkdir -p "$scratch"
nonce="$(cat /proc/sys/kernel/random/uuid)-$$"
cat > "$scratch/BUCK" <<'BUCK'
load("@gate//rules:c.bzl", "c_library", "c_test")
c_library(name = "l", srcs = ["l.c"], headers = ["l.h"])
c_test(name = "t", srcs = ["t.c"], deps = [":l"])
BUCK
printf 'int scratch_one(void);\n' > "$scratch/l.h"
# The nonce lands in the object file, so compile, archive and link cannot be cache hits.
printf '#include "l.h"\nconst char scratch_nonce[] = "%s";\nint scratch_one(void) { return 1; }\n' "$nonce" > "$scratch/l.c"
printf '#include "l.h"\nconst char scratch_nonce_t[] = "%s";\nint main(void) { return scratch_one() == 1 ? 0 : 1; }\n' "$nonce" > "$scratch/t.c"
must_pass test //selftest/scratch:t
"${B[@]}" log what-ran 2>/dev/null | strip_ansi > "$out/whatran.txt"
for want in "(c_compile l.c)" "(c_compile t.c)" "(archive " "(cxx_link_executable)"; do
  grep -qF "$want" "$out/whatran.txt" || fail "$CUR: no $want action in what-ran" "$out/whatran.txt"
done
grep -q '^test.run' "$out/whatran.txt" || fail "$CUR: no test.run in what-ran" "$out/whatran.txt"
# Fresh-nonce actions (the scratch targets and their test run) must have executed on RE. Dependency actions (the
# fetched toolchain, the sysroot, ctest) are not nonce-stamped, so a cache hit on them is legitimate and depends on
# farm and daemon history; they may be `cache` or `re`. Nothing may be `local`.
if grep -v '^Showing' "$out/whatran.txt" | awk -F'\t' '
    NF >= 3 && ($1 == "test.run" || $2 ~ /^root\/\/selftest\/scratch:/) && $3 !~ /^re\(/ { bad = 1 }
    END { exit !bad }'; then
  fail "$CUR: a fresh-nonce action did not run on RE" "$out/whatran.txt"
fi
if grep -v '^Showing' "$out/whatran.txt" | awk -F'\t' 'NF >= 3 && $3 !~ /^(re\(|cache)/ { bad = 1 } END { exit !bad }'; then
  fail "$CUR: an action ran locally or on an unknown executor" "$out/whatran.txt"
fi
grep -q "local: 0)" "$out/$step.log" || fail "$CUR: local executions reported" "$out/$step.log"
rm -rf "$scratch"

begin "hermetic: no action command references host paths or the host clang"
seen=0
for plat in release san cov fuzz; do
  query="deps(//examples/hello:hello_test)"
  [ "$plat" != fuzz ] || query="deps(//examples/bad/fuzzme:fuzzme)"
  "${B[@]}" aquery --target-platforms "${PLAT}$plat" "$query" --output-attribute=cmd > "$out/aquery.json" 2> "$out/aquery.log" || fail "$CUR: aquery failed" "$out/aquery.log"
  bash selftest/tool.sh holds '[to_entries[] | select(.value | objects // error("not an action") | .cmd | . != null and . != "") | .key as $action | .value.cmd | text
      | {action: $action, token: (splits("[\\s,\\[\\]]+") | select((startswith("/") and . != "/bin/sh")
          or (test("(^|/)(gcc|cc|c\\+\\+|ld|clang|clang\\+\\+|clang-\\d+)$") and (startswith("buck-out/") | not))))},
        (select(test("(^|[\\s=:\\x27\"])/(usr/include|usr/lib|usr/local|usr/bin|lib|lib64|opt)(/|\\b)")) | {action: $action, path: .[:400]}),
        (select(contains("clang") and (contains("buck-out/v2/art/toolchains/") | not)) | {action: $action, clang: "not from the fetched archive"})] == []' "$out/aquery.json" ||
    fail "$CUR: $plat"
  seen=$((seen + $(jq '[.[].cmd | select(. != null and . != "")] | length' "$out/aquery.json")))
done
[ "$seen" -gt 0 ] || fail "$CUR: no command"
echo "checked $seen action commands"

begin "every C target of native/ is built by the rules of native/c.bzl (#561, #460): each compile runs native/compile.sh and each link native/link.sh, so all take c.bzl's one set of flags; any other C action of native/ is red"
# c_actions PLATFORM SCOPE TARGET...: the run actions of TARGET... and their deps on PLATFORM, sorted out by selftest/native_c_actions.jq
c_actions() {
  local platform="$1" scope="$2"; shift 2
  "${B[@]}" aquery --target-platforms "toolchains//:$platform" "deps(set($*))" --output-all-attributes > "$out/c_actions.json" 2> "$out/c_actions.log" ||
    fail "$CUR: aquery failed" "$out/c_actions.log"
  jq --arg scope "$scope" -f selftest/native_c_actions.jq "$out/c_actions.json" > "$out/c_actions.result" ||
    fail "$CUR: the actions could not be sorted out" "$out/c_actions.result"
}
packages="$(git ls-files 'native/*BUCK' ':!native/tests/oracle' | sed 's#^#//#; s#/BUCK$#:#' | tr '\n' ' ')"
for platform in linux_release linux_san; do
  "${B[@]}" cquery --target-platforms "toolchains//:$platform" "set($packages)" --output-attribute buck.type > "$out/kinds.json" 2> "$out/kinds.log" ||
    fail "$CUR: cquery failed" "$out/kinds.log"
  mapfile -t targets < <(jq -r 'keys[] | sub(" .*"; "") | sub("^root"; "")' "$out/kinds.json")
  binaries="$(jq '[.[] | select(.["buck.type"] == "_rigor_binary")] | length' "$out/kinds.json")"
  [ "${#targets[@]}" -gt 100 ] && [ "$binaries" -gt 20 ] || fail "$CUR: these are not all the targets of native/" "$out/kinds.json"
  c_actions "$platform" 'root//native' "${targets[@]}"
  jq -e --argjson binaries "$binaries" '.compiles > 40 and .links == $binaries and .wrong == []' "$out/c_actions.result" > /dev/null ||
    fail "$CUR: $platform" "$out/c_actions.result"
  jq -r '"  '"$platform"': \(.compiles) compiles through compile.sh, \(.links) links through link.sh, nothing else"' "$out/c_actions.result"
done
mkdir -p "$scratch"
# A program of the prelude's own C rule, with flags of its own, beside one of native/c.bzl: only the first is wrong, at its compile and its link.
cat > "$scratch/BUCK" <<'BUCK'
load("//native:c.bzl", "rigor_c_binary")
rigor_c_binary(name = "through", srcs = ["through.c"])
cxx_binary(name = "around", srcs = ["around.c"], compiler_flags = ["-w"])
BUCK
for name in through around; do printf 'int main(void) { return 0; }\n' > "$scratch/$name.c"; done
c_actions linux_release 'root//selftest/scratch:' //selftest/scratch:through //selftest/scratch:around
jq -e '.compiles == 1 and .links == 1 and ([.wrong[].owner] | unique) == ["root//selftest/scratch:around"] and ([.wrong[].category] | length) >= 2' \
  "$out/c_actions.result" > /dev/null || fail "$CUR: a prelude cxx_binary is not wrong, or a c.bzl one is" "$out/c_actions.result"
jq -r '"  planted: \([.wrong[].category] | unique | join(", ")) of the prelude cxx_binary are wrong, the c.bzl binary is not"' "$out/c_actions.result"
rm -rf "$scratch"

begin "warm: a second build executes 0 actions"
must_pass build //examples/hello:hello
must_pass build //examples/hello:hello
n="$("${B[@]}" log what-ran 2>/dev/null | strip_ansi | grep -vc '^Showing\|^$')"
[ "$n" = 0 ] || fail "$CUR: $n actions executed on the second build"

begin "wasm32 (P008): examples/wasm builds tally_wasm.wasm exporting exactly tally_char (both forms), its native test passes"
wasm_out() { awk '/tally_wasm/ && /buck-out/ {print $2}' "$1" | tail -1; }
must_pass test //examples/wasm:tally_test
log="$out/$step.default.log"
run "$log" build //examples/wasm:tally_wasm --show-output || fail "$CUR: build failed" "$log"
w1="$(wasm_out "$log")"
[ -f "$w1" ] && [ "${w1##*/}" = tally_wasm.wasm ] || fail "$CUR: no tally_wasm.wasm" "$log"
# The bytes of the export section: two exports, memory 0 as "memory" and a function as "tally_char". Its index is the last byte.
run "$out/exports.log" run toolchains//:llvm-objcopy -- --dump-section=EXPORT="$out/exports" "$root/$w1" /dev/null || fail "$CUR: llvm-objcopy" "$out/exports.log"
printf '\2\6memory\2\0\12tally_char\0' > "$out/expected"
head -c -1 "$out/exports" | cmp - "$out/expected" || fail "$CUR: the exports are not exactly the memory and tally_char"
log="$out/$step.flag.log"
run "$log" build --target-platforms toolchains//:wasm32_release //examples/wasm:tally_wasm --show-output || fail "$CUR: build failed" "$log"
w2="$(wasm_out "$log")"
cmp -s "$w1" "$w2" || fail "$CUR: --target-platforms toolchains//:wasm32_release built a different module" "$log"
"${B[@]}" aquery 'deps(//examples/wasm:tally_wasm)' --output-attribute=cmd 2>/dev/null > "$out/wasm_aquery.json" \
  || fail "$CUR: aquery failed"
# The gate's own compile of fsl.c carries every flag inline (the prelude's compiles of tally.c use an argsfile).
compile="--target=wasm32-unknown-unknown -nostdinc -mbulk-memory -nostdlib -std=c17 -O2 -Werror -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion
  -Wshadow -Wcast-qual -Wcast-align -Wcast-function-type -Wvla -Wexpansion-to-defined -Wdate-time -Wframe-larger-than=512 -Wformat=2 -Wnull-dereference -Wimplicit-fallthrough -ffreestanding"
link="--no-entry --export=tally_char -z stack-size=65536 --initial-memory=2097152 --max-memory=2097152 --strip-debug"
bash selftest/tool.sh holds --arg compile "$compile" --arg link "$link" '[.[] | objects // error("not an action") | [.cmd // "" | splits("[\\s,\\[\\]\"\\x27]+")]] as $commands
  | [$commands[] | select(any(endswith("fsl.c")) and index("-c"))] as $compiles | [$commands[] | select(index("-flavor") and index("wasm"))] as $links
  | ($compiles | length) == 1 and ($links | length) == 1
    and ([$compile | splits("\\s+")] - $compiles[0]) == [] and ([$link | splits("\\s+")] - $links[0]) == []
    and ([$compiles[0][] | select(contains("sysroot") or test("^(-fsanitize|-fprofile|-fcoverage-mapping|-g)"))] == [])
    and ([$links[0][] | select(startswith("--export"))] | length) == 1' "$out/wasm_aquery.json" || fail "$CUR" "$out/wasm_aquery.json"
echo "wasm32 compile and link commands as documented"

begin "wasm32: libc headers other than <string.h> do not exist, an undefined symbol and a missing export fail the link; memchr links"
mkdir -p "$scratch"
for hdr in stdio.h stdlib.h errno.h unistd.h; do
  printf '#include <%s>\nint w(void) { return 1; }\n' "$hdr" > "$scratch/w.c"
  printf 'load("@gate//rules:c.bzl", "c_library", "c_wasm")\nc_library(name = "w", srcs = ["w.c"])\nc_wasm(name = "m", deps = [":w"], exports = ["w"])\n' > "$scratch/BUCK"
  must_fail_with "'$hdr' file not found" build //selftest/scratch:m
done
printf 'unsigned long malloc_size(void);\nint w(void) { return (int)malloc_size(); }\n' > "$scratch/w.c"
must_fail_with "undefined symbol: malloc_size" build //selftest/scratch:m
printf '#include <stddef.h>\n#include <string.h>\nint w(void) { static const char text[] = "abc"; return memchr(text, 99, sizeof text) != NULL; }\n' > "$scratch/w.c"
must_pass build //selftest/scratch:m
printf 'int w(void) { return 1; }\n' > "$scratch/w.c"
printf 'load("@gate//rules:c.bzl", "c_library", "c_wasm")\nc_library(name = "w", srcs = ["w.c"])\nc_wasm(name = "m", deps = [":w"], exports = ["w", "nope"])\n' > "$scratch/BUCK"
must_fail_with "symbol exported via --export not found: nope" build //selftest/scratch:m
printf 'load("@gate//rules:c.bzl", "c_library", "c_wasm")\nc_library(name = "w", srcs = ["w.c"], system_libs = ["pthread"])\nc_wasm(name = "m", deps = [":w"], exports = ["w"])\n' > "$scratch/BUCK"
must_fail_with "a wasm32 module links none" build //selftest/scratch:m
rm -rf "$scratch"

begin "wasm32: memcpy, memmove and memset of fsl.c, run natively under other names: every length to 80 at every alignment, overlap both ways; in a module each is one memory.copy or memory.fill, none of the nine calls anything, and a product's copy of four bytes is a load"
mkdir -p "$scratch"
own='s/\b(mem(cpy|move|set|cmp|chr)|str(len|n?cmp|chr))\(/own_\1(/g'
sed -E "$own" toolchains/wasm/include/string.h | sed 's/C_RIGOR_GATE_WASM_STRING_H/OWN_STRING_H/' > "$scratch/own_string.h"
sed -E "$own; s/<string\.h>/\"own_string.h\"/" toolchains/wasm/rt/fsl.c > "$scratch/own_string.c"
cp selftest/wasm_strings/copy_test.c "$scratch/"
printf '#include <string.h>\n#include <stddef.h>\nvoid w(char *to, const char *from, size_t n);\nvoid w(char *to, const char *from, size_t n) { memcpy(to, from, n); memmove(to + 1, to, n); memset(to, 7, n); }\nunsigned four(const char *from);\nunsigned four(const char *from) { unsigned out; memcpy(&out, from, sizeof out); return out; }\n' > "$scratch/w.c"
cat > "$scratch/BUCK" <<'BUCK'
load("@gate//rules:c.bzl", "c_library", "c_test", "c_wasm")
c_library(name = "own_string", srcs = ["own_string.c"], headers = ["own_string.h"])
c_test(name = "copy_test", srcs = ["copy_test.c"], deps = [":own_string"])
c_library(name = "w", srcs = ["w.c"])
c_wasm(name = "m", deps = [":w"], exports = ["four", "memcpy", "memmove", "memset", "memcmp", "memchr", "strlen", "strcmp", "strncmp", "strchr"])
BUCK
must_pass test //selftest/scratch:copy_test
must_pass test --target-platforms ${PLAT}san //selftest/scratch:copy_test
log="$out/$step.log"
run "$log" build //selftest/scratch:m --show-output || fail "$CUR: build failed" "$log"
module="$(awk '/buck-out/ {print $2}' "$log" | tail -1)"
run "$out/copies.log" run toolchains//:llvm-objdump -- -d --no-show-raw-insn --disassemble-symbols=memcpy,memmove,memset "$root/$module" \
  || fail "$CUR: llvm-objdump" "$out/copies.log"
run "$out/all.log" run toolchains//:llvm-objdump -- -d --no-show-raw-insn --disassemble-symbols=four,memcmp,memchr,strlen,strcmp,strncmp,strchr "$root/$module" \
  || fail "$CUR: llvm-objdump" "$out/all.log"
[ "$(grep -c 'memory\.copy' "$out/copies.log")" = 2 ] && [ "$(grep -c 'memory\.fill' "$out/copies.log")" = 1 ] \
  || fail "$CUR: not one memory.copy each and one memory.fill" "$out/copies.log"
if grep -E '[[:space:]](call|call_indirect)[[:space:]]' "$out/copies.log" "$out/all.log"; then fail "$CUR: a string function calls a function"; fi
[ "$(grep -cE '^[0-9a-f]+ <' "$out/all.log")" = 7 ] || fail "$CUR: not all of the nine are in the module" "$out/all.log"
awk '/^[0-9a-f]+ </ {on = /<four>/} on' "$out/all.log" | grep -q 'i32\.load' || fail "$CUR: a copy of four bytes is not a load" "$out/all.log"
rm -rf "$scratch"

begin "wasm32: small_wasm = True ends the flags of a c_library with -Os there, and changes no command of another platform; it is True or False, and c_library's alone (#835)"
mkdir -p "$scratch"
printf 'int w(void);\nint w(void) { return 1; }\n' > "$scratch/w.c"
cat > "$scratch/BUCK" <<'BUCK'
load("@gate//rules:c.bzl", "c_library")
c_library(name = "for_speed", srcs = ["w.c"])
c_library(name = "for_size", srcs = ["w.c"], small_wasm = True)
c_library(name = "said_no", srcs = ["w.c"], small_wasm = False)
BUCK
for platform in wasm32_release linux_release linux_san linux_cov linux_fuzz linux_msan linux_tsan android_release; do
  if [ "$platform" = wasm32_release ]; then more='["-Os"]'; else more='[]'; fi
  "${B[@]}" aquery --target-platforms "toolchains//:$platform" 'deps(set(//selftest/scratch:for_speed //selftest/scratch:for_size //selftest/scratch:said_no))' \
    --output-attribute='^(category|identifier|cmd|contents)$' > "$out/small.json" 2> "$out/small.log" || fail "$CUR: aquery failed ($platform)" "$out/small.log"
  # Every action of a library, its own name taken out: the compile, the archive and the argument files the compile reads. `own` is the file of the rule's flags.
  bash selftest/tool.sh holds --argjson more "$more" '. as $all
    | def actions($name): [$all | to_entries[] | select(.key | contains("//selftest/scratch:" + $name + " ")) | .value | objects | select(.category != null)
        | tojson | gsub($name; "LIBRARY") | fromjson];
      def own: map(select(.category == "write" and .identifier == ".c.target_cxx_args") | .contents | text | split("\n") | map(select(. != "")));
      def rest: map(select(.category != "write" or .identifier != ".c.target_cxx_args")) | sort_by(tojson);
      actions("for_speed") as $speed | actions("for_size") as $size | actions("said_no") as $no
    | ($speed | own) as $flags
    | ($flags | length) == 1 and ($flags[0] | index("-Werror")) != null and ([$speed[] | select(.category == "c_compile")] | length) == 1
      and ($size | own) == [$flags[0] + $more] and ($size | rest) == ($speed | rest)
      and ($no | own) == $flags and ($no | rest) == ($speed | rest)
      and ($more == [] or [$flags[0][] | select(startswith("-O"))] == ["-O2"])' "$out/small.json" || fail "$CUR: $platform" "$out/small.json"
  echo "  $platform: small_wasm adds $more"
done
must_pass build --target-platforms toolchains//:wasm32_release //selftest/scratch:for_size
reject "small_wasm. must be True or False, got \"-O3\"" c_library 'srcs = ["w.c"], small_wasm = "-O3"'
reject "small_wasm. must be True or False, got \\[" c_library 'srcs = ["w.c"], small_wasm = ["-Os"]'
reject "small_wasm. must be True or False, got 1" c_library 'srcs = ["w.c"], small_wasm = 1'
for macro in c_binary c_test c_fuzz; do
  reject "small_wasm. extra named parameter" "$macro" 'srcs = ["w.c"], small_wasm = True'
done
rm -rf "$scratch"

begin "android: a function that nothing reaches is not in the shared object, one reached through a table is; -ffunction-sections is in no other mode (#838)"
mkdir -p "$scratch"
cat > "$scratch/some.h" <<'C'
int called(int value);
int pointed_at(int value);
int left_over(int value);
C
printf '#include "selftest/scratch/some.h"\nint called(int value) { return value + 1; }\nint pointed_at(int value) { return value + 2; }\nint left_over(int value) { return value + 3; }\n' > "$scratch/some.c"
cat > "$scratch/entry.c" <<'C'
#include <stddef.h>

#include "selftest/scratch/some.h"

void ANativeActivity_onCreate(int *activity, const void *saved, size_t size);

static int (*const table[])(int) = {called, pointed_at};

void ANativeActivity_onCreate(int *activity, const void *saved, size_t size) {
    *activity = saved == NULL ? called(*activity) : table[size % 2](*activity);
}
C
cat > "$scratch/BUCK" <<'BUCK'
load("@gate//rules:c.bzl", "c_android_so", "c_library")
c_library(name = "some", srcs = ["some.c"], headers = ["some.h"])
c_android_so(name = "app", srcs = ["entry.c"], deps = [":some"], exports = ["ANativeActivity_onCreate"])
BUCK
must_pass build --target-platforms toolchains//:android_release //selftest/scratch:app --show-output
so="$root/$(awk '/scratch:app / && /buck-out/ { print $2 }' "$out/$step.log" | tail -1)"
run "$out/symbols.log" run toolchains//:ndk-llvm-readelf -- --syms --wide "$so" || fail "$CUR: llvm-readelf failed" "$out/symbols.log"
kept="$(awk '$4 == "FUNC" && $8 ~ /^(called|pointed_at|left_over)$/ { print $8 }' "$out/symbols.log" | sort -u | paste -s -d ' ')"
echo "  in the object: $kept"
[ "$kept" = "called pointed_at" ] || fail "$CUR: the object holds: $kept" "$out/symbols.log"
for platform in android_release linux_release linux_san linux_cov linux_fuzz linux_msan linux_tsan wasm32_release; do
  if [ "$platform" = android_release ]; then want=1; else want=0; fi
  "${B[@]}" aquery --target-platforms "toolchains//:$platform" 'deps(//selftest/scratch:some)' --output-attribute='^(category|identifier|cmd|contents)$' \
    > "$out/sections.json" 2> "$out/sections.log" || fail "$CUR: aquery failed ($platform)" "$out/sections.log"
  bash selftest/tool.sh holds --argjson want "$want" '[to_entries[] | select(.key | contains("//selftest/scratch:some ")) | .value | objects
      | select(.category == "write" and .identifier == ".c.target_cxx_args") | .contents | text | split("\n")[]] as $flags
    | ($flags | index("-Werror")) != null and ([$flags[] | select(. == "-ffunction-sections")] | length) == $want
      and ([$flags[] | select(test("^-f(no-)?(function|data)-sections$"))] | length) == $want' "$out/sections.json" || fail "$CUR: $platform" "$out/sections.json"
done
rm -rf "$scratch"

begin "release and san programs and tests bind every library function when they start; cov, without the flag, shows that the look can tell (#932)"
for mode in release san cov; do
  for target in hello hello_test; do
    must_pass build --target-platforms "${PLAT}$mode" "//examples/hello:$target" --show-output
    program="$root/$(awk -v name="//examples/hello:$target" 'index($1, name) && /buck-out/ { print $2 }' "$out/$step.log" | tail -1)"
    run "$out/bind.log" run toolchains//:ndk-llvm-readelf -- --dynamic-table --program-headers --wide "$program" || fail "$CUR: llvm-readelf failed" "$out/bind.log"
    grep -q 'NEEDED.*libc\.so' "$out/bind.log" || fail "$CUR: $mode $target has no table of libraries" "$out/bind.log"
    if grep -Eq 'FLAGS_1.*NOW' "$out/bind.log" && grep -q GNU_RELRO "$out/bind.log"; then bound=at-start; else bound=late; fi
    echo "  $mode $target: $bound"
    case "$mode $bound" in "release at-start" | "san at-start" | "cov late") ;; *) fail "$CUR: $mode $target binds $bound" "$out/bind.log" ;; esac
  done
done

fi # the end of part 1
if in_part 2; then # part 2: the gate's own programs, //native/..., in release and in san
begin "the gate's own programs and their checks build: //native/... in release and in san"
# The checks whose cases need a bwrap sandbox run locally (native/check.bzl, sandbox = True), so only where bwrap runs: elsewhere they are left out,
# but in a CI job (CI set and not false, as tools/buck2-auto reads it) a missing sandbox fails the step, with what the probe said.
native_query() { # native_query PROBE...: the query of the targets to build, by what PROBE says of bwrap (native/tests/replay sandbox)
  local said
  said=$("$@" 2>&1) && [ "$said" = bwrap ] && { echo '//native/...'; return; }
  if [ -n "${CI:-}" ] && [ "$CI" != false ]; then echo "a CI job runs the checks that need bwrap, and $* says: ${said:-nothing}" >&2; return 1; fi
  echo '//native/... - attrfilter(sandbox, True, //native/...)'
}
query_is() { # query_is WANT CI PROBE...: native_query with that CI ends as WANT says (fails, all or some)
  local want=$1 got
  got=$(CI=$2 native_query "${@:3}" 2> /dev/null) || got=fails
  case $got in '//native/...') got=all ;; '//native/... - '*) got=some ;; esac
  [ "$got" = "$want" ] || fail "$CUR: with CI=$2 and a probe that says $("${@:3}" 2>&1), the query is $got, not $want"
}
query_is all true echo bwrap
query_is some '' echo none
query_is some false echo none
query_is fails true echo none
query_is fails true false
sandbox_here() { # what the probe says, or none on a machine whose configuration says that nothing of a build runs there ([script_check] local = false)
  if "${B[@]}" audit config script_check.local 2> /dev/null | grep -Eq '^ *local = false$'; then echo none; else native/tests/replay sandbox; fi
}
query=$(native_query sandbox_here 2> "$out/sandbox.log") || fail "$CUR: the checks that need bwrap cannot run here" "$out/sandbox.log"
"${B[@]}" uquery "$query" > "$out/native.targets" 2> "$out/native.log" || fail "$CUR: buck2 uquery $query failed" "$out/native.log"
[ -s "$out/native.targets" ] || fail "$CUR: buck2 uquery $query names no target"
native_build() { # as must_pass, and on a failure the first actions that failed with their output: the tail alone lists only target names
  local log="$out/$step.log"
  run "$log" "$@" && return
  grep -m 3 -A 20 'Action failed' "$log" | head -n 60 >&2
  fail "$CUR: buck2 $* failed" "$log"
}
native_build build "@$out/native.targets"
native_build build --target-platforms ${PLAT}san "@$out/native.targets"

fi # the end of part 2
[ "$part" = all ] || echo "part $part of $parts"
echo "ALL CHECKS PASSED ($step)"
