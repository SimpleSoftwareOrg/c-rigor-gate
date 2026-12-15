#!/usr/bin/env bash
# What the pinned tools and the built programs load from the machine: nothing but glibc (docs/toolchain.md, "What may load from the
# machine"). Two halves:
#   1. the audits Buck2 builds: toolchains//:llvm_needed (every ELF file of the llvm tree), `<name>_needed` of a c_binary, and the
#      `[needed]` listing that `<name>_results` (release, san) and a fuzz run take before they run their binary; each listing names
#      only glibc libraries;
#      They are red for each kind of program that loads more. X11 is the one exception: a program may load its four libraries when a target
#      that it links declares system_libs = ["X11"], the listing names that target, and [rigor] glibc_only = true refuses the declaration;
#   2. a smoke run in an image that has glibc and nothing else: static busybox (no /lib of its own) and the seven glibc files of the
#      pinned Ubuntu 24.04 (libc, libm, libpthread, librt, libdl, libresolv, the loader). There, with no network and every input read
#      only, the llvm tree's clang compiles and its lld links a program against the sysroot, which then runs; llvm-ar, llvm-objdump and
#      llvm-symbolizer start; and the release program, the release and san tests and a libFuzzer binary of the gate's own fixtures run.
# Usage: selftest/glibc_only.sh [--or-skip]   (--or-skip: a host without docker says so and passes; the hosted runners have docker)
# Needs bash, docker and tools/buck2.
set -uo pipefail
export LC_ALL=C
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$root" || exit 1
export TMPDIR="${TMPDIR:-/var/tmp}"
or_skip=0
[ "${1:-}" = --or-skip ] && { or_skip=1; shift; }
[ $# = 0 ] || { echo "usage: selftest/glibc_only.sh [--or-skip]" >&2; exit 2; }

step=0
fail() { echo "FAIL [$step]: $1" >&2; [ -z "${2:-}" ] || { echo "---- $2 ----" >&2; tail -n 40 "$2" >&2; }; exit 1; }
begin() { step=$((step + 1)); echo "[$step] $1"; }

ubuntu=ubuntu@sha256:b7521181b30c566b297c6b60a0a59124213353c05552c67c76285ffef2866486
busybox=busybox@sha256:d08c8fa1bd2ff48a2e28bab531d5076edf66eed42730a526557206210ebe529c
glibc=(libc.so.6 libm.so.6 libpthread.so.0 librt.so.1 libdl.so.2 libresolv.so.2 ld-linux-x86-64.so.2)

if ! command -v docker > /dev/null || ! docker info > /dev/null 2>&1; then
  [ "$or_skip" = 1 ] || fail "this host has no docker"
  echo "SKIPPED: no docker here"
  exit 0
fi
work="$(realpath "$(mktemp -d "$TMPDIR/glibc-only.XXXXXX")")"
tag="crg-glibc-only:${work##*.}"
scratch=selftest/scratch_glibc_only
cleanup() { rm -rf "$scratch"; docker image rm -f "$tag" > /dev/null 2>&1; rm -rf "$work"; }
trap cleanup EXIT
trap 'exit 2' HUP INT QUIT TERM

listing() { # listing PLATFORM TARGET...: "TARGET PATH" lines of the build, into $work/listing
  tools/buck2 build --console simple --target-platforms "toolchains//:linux_$1" --show-full-output "${@:2}" > "$work/listing" 2> "$work/build.log" ||
    fail "the build of ${*:2} for linux_$1 failed" "$work/build.log"
}
path_of() { awk -v target="$1" '$1 == target { print $2 }' "$work/listing"; }

begin "the audits: the llvm tree, a c_binary, the release and san results and a fuzz run load nothing but glibc"
only_glibc() { # only_glibc FILE: every line names glibc libraries only
  [ -s "$1" ] || fail "empty listing $1"
  if grep -v -E '^[^:]+:( (libc\.so\.6|libm\.so\.6|libpthread\.so\.0|librt\.so\.1|libdl\.so\.2|libresolv\.so\.2|ld-linux-x86-64\.so\.2))*$' "$1" > "$work/extra"; then
    fail "a listing names more than glibc" "$work/extra"
  fi
}
listing release toolchains//:llvm_needed toolchains//:llvm toolchains//:sysroot root//examples/hello:hello_needed root//examples/hello:hello \
  root//examples/hello:hello_test "root//examples/hello:hello_test_results[needed]"
cp "$work/listing" "$work/release"
tree_listing="$(path_of toolchains//:llvm_needed)"
grep -q '^bin/lld: libxml2.so.2 ' "$tree_listing" || fail "toolchains//:llvm_needed lists no bin/lld with libxml2.so.2" "$tree_listing"
only_glibc "$(path_of root//examples/hello:hello_needed)"
only_glibc "$(path_of "root//examples/hello:hello_test_results[needed]")"
listing san root//examples/hello:hello_test "root//examples/hello:hello_test_results[needed]"
cp "$work/listing" "$work/san"
only_glibc "$(path_of "root//examples/hello:hello_test_results[needed]")"
listing fuzz root//selftest/fuzz_product/clean:fz__bin "root//selftest/fuzz_product/clean:fz[needed]"
cp "$work/listing" "$work/fuzz"
only_glibc "$(path_of "root//selftest/fuzz_product/clean:fz[needed]")"

begin "the audit is red for a library that is not glibc, a runpath, another interpreter and a tree without its libraries"
llvm="$(awk '$1 == "toolchains//:llvm" { print $2 }' "$work/release")"
sysroot="$(awk '$1 == "toolchains//:sysroot" { print $2 }' "$work/release")"
mkdir -p "$work/bad/tree"
printf 'int main(void) { return 0; }\n' > "$work/bad/main.c"
audit() { rules/needed_check.sh "$llvm/bin/llvm-objdump" "$llvm/bin/llvm-objcopy" "$work/bad/listing" "$@" > "$work/bad/log" 2>&1; }
refused() { # refused WANTED FLAG...: a program linked with FLAG... is refused with WANTED
  local wanted=$1
  shift
  "$llvm/bin/clang-19" --target=x86_64-linux-gnu --sysroot="$sysroot" -fuse-ld=lld -o "$work/bad/program" "$work/bad/main.c" "$@" > "$work/bad/link" 2>&1 ||
    fail "the program with $* did not link" "$work/bad/link"
  if audit product "$work/bad/program"; then fail "the audit passed a program linked with $*"; fi
  grep -qF -- "$wanted" "$work/bad/log" || fail "the audit of $* does not say: $wanted" "$work/bad/log"
}
refused 'needs libgcc_s.so.1, which is not part of glibc' -Wl,--no-as-needed -lgcc_s
refused 'needs libX11.so.6, which is not part of glibc, and no target that it links declares system_libs = ["X11"]' -Wl,--no-as-needed -lX11 -lxcb -lXau -lXdmcp
audit product "$work/bad/program" X11=root//pkg:window || fail "the audit refused X11, declared by root//pkg:window" "$work/bad/log"
grep -qxF 'X11 of the machine, declared by root//pkg:window' "$work/bad/listing" || fail "the listing does not name the declaring target" "$work/bad/listing"
"$llvm/bin/clang-19" --target=x86_64-linux-gnu --sysroot="$sysroot" -fuse-ld=lld -o "$work/bad/program" "$work/bad/main.c" -Wl,--no-as-needed -lgcc_s
if audit product "$work/bad/program" X11=root//pkg:window; then fail "a declaration of X11 let libgcc_s through"; fi
if audit product "$(awk '$1 == "root//examples/hello:hello" { print $2 }' "$work/release")" GL=root//pkg:window; then fail "the audit took a declaration of another library than X11"; fi
refused 'has the RUNPATH /opt/lib' -Wl,-rpath,/opt/lib
refused 'has the program interpreter /opt/ld.so' -Wl,--dynamic-linker=/opt/ld.so
cp "$llvm/bin/llvm-ar" "$work/bad/tree/llvm-ar"
if audit tree "$work/bad/tree"; then fail "the audit passed a tree whose program has none of its libraries"; fi
grep -qF 'llvm-ar needs libstdc++.so.6, which is neither glibc nor in the tree' "$work/bad/log" || fail "the audit of the tree does not name libstdc++" "$work/bad/log"

begin "X11 in the build: the listing names the target that declares it, also through another library; with [rigor] glibc_only = true it does not load"
mkdir -p "$scratch/x11" "$scratch/app"
cp selftest/x11_product/xlink.h selftest/x11_product/xlink.c selftest/x11_product/xlink_test.c "$scratch/x11/"
sed -i 's|scratch_x11/ok|scratch_glibc_only/x11|' "$scratch/x11/xlink_test.c"
cat > "$scratch/x11/BUCK" <<'BUCK'
load("@gate//rules:c.bzl", "c_library", "c_test")
c_library(name = "xlink", srcs = ["xlink.c"], headers = ["xlink.h"], system_libs = ["X11"], visibility = ["PUBLIC"])
c_library(name = "over", srcs = ["over.c"], headers = ["over.h"], deps = [":xlink"], visibility = ["PUBLIC"])
c_test(name = "xlink_test", srcs = ["xlink_test.c"], deps = [":xlink"])
BUCK
printf '#ifndef OVER_H\n#define OVER_H\nint over_one(void);\n#endif\n' > "$scratch/x11/over.h"
printf '#include "%s/x11/over.h"\n\nint over_one(void)\n{\n    return 1;\n}\n' "$scratch" > "$scratch/x11/over.c"
cat > "$scratch/app/BUCK" <<BUCK
load("@gate//rules:c.bzl", "c_binary")
c_binary(name = "app", srcs = ["app.c"], deps = ["//$scratch/x11:over"])
BUCK
printf '#include "%s/x11/over.h"\n\nint main(void)\n{\n    return over_one() - 1;\n}\n' "$scratch" > "$scratch/app/app.c"
for mode in release san; do
  listing "$mode" "root//$scratch/x11:xlink_test_results[needed]" "root//$scratch/app:app_needed"
  for target in "root//$scratch/x11:xlink_test_results[needed]" "root//$scratch/app:app_needed"; do
    grep -qxF "X11 of the machine, declared by root//$scratch/x11:xlink" "$(path_of "$target")" || fail "$target ($mode) does not name root//$scratch/x11:xlink" "$(path_of "$target")"
  done
done
if tools/buck2 build --console simple --target-platforms toolchains//:linux_release -c rigor.glibc_only=true "root//$scratch/app:app" > "$work/switch.log" 2>&1; then
  fail "a target that declares X11 loaded with [rigor] glibc_only = true"
fi
grep -qF "c_library: //$scratch/x11:xlink declares system_libs = [\"X11\"], and [rigor] glibc_only = true allows no system library but glibc's" "$work/switch.log" ||
  fail "the refusal does not name //$scratch/x11:xlink" "$work/switch.log"
sed -i 's/"X11"/"pthread"/' "$scratch/x11/BUCK"
tools/buck2 build --console simple --target-platforms toolchains//:linux_release -c rigor.glibc_only=true "root//$scratch/app:app_needed" > "$work/switch.log" 2>&1 ||
  fail "[rigor] glibc_only = true refused system_libs = [\"pthread\"], which is glibc's" "$work/switch.log"
rm -rf "$scratch"

begin "an image with glibc and nothing else: static busybox and the seven glibc files of the pinned Ubuntu 24.04"
for image in "$ubuntu" "$busybox"; do
  docker image inspect "$image" > /dev/null 2>&1 || docker pull -q "$image" > /dev/null || fail "docker cannot pull $image"
done
{
  echo "FROM $ubuntu AS glibc"
  echo "FROM $busybox"
  for name in "${glibc[@]}"; do echo "COPY --from=glibc /usr/lib/x86_64-linux-gnu/$name /lib/x86_64-linux-gnu/$name"; done
  echo "COPY --from=glibc /usr/lib/x86_64-linux-gnu/ld-linux-x86-64.so.2 /lib64/ld-linux-x86-64.so.2"
} > "$work/Dockerfile"
DOCKER_BUILDKIT=1 docker build -q -t "$tag" -f "$work/Dockerfile" "$work" > "$work/image.log" 2>&1 || fail "the image did not build" "$work/image.log"
docker run --rm --pull=never --network none "$tag" sh -c 'find / -xdev -name "*.so*" | sort' > "$work/libs" 2>&1 || fail "the image does not start" "$work/libs"
printf '%s\n' /lib/x86_64-linux-gnu/ld-linux-x86-64.so.2 /lib/x86_64-linux-gnu/libc.so.6 /lib/x86_64-linux-gnu/libdl.so.2 \
  /lib/x86_64-linux-gnu/libm.so.6 /lib/x86_64-linux-gnu/libpthread.so.0 /lib/x86_64-linux-gnu/libresolv.so.2 \
  /lib/x86_64-linux-gnu/librt.so.1 /lib64/ld-linux-x86-64.so.2 > "$work/wanted"
diff "$work/wanted" "$work/libs" > "$work/diff" || fail "the image has other libraries than glibc's" "$work/diff"

mkdir -p "$work/run"
cp "$(awk '$1 == "root//examples/hello:hello" { print $2 }' "$work/release")" "$work/run/hello"
cp "$(awk '$1 == "root//examples/hello:hello_test" { print $2 }' "$work/release")" "$work/run/test_release"
cp "$(awk '$1 == "root//examples/hello:hello_test" { print $2 }' "$work/san")" "$work/run/test_san"
cp "$(awk '$1 == "root//selftest/fuzz_product/clean:fz__bin" { print $2 }' "$work/fuzz")" "$work/run/fuzz"
printf 'int main(void) { return 7; }\n' > "$work/run/seven.c"
cat > "$work/run/smoke.sh" <<'SMOKE'
set -eu
cd /tmp
/llvm/bin/ld.lld --version
/llvm/bin/clang-19 --version | head -n 1
/llvm/bin/llvm-ar --version | head -n 2 | tail -n 1
/llvm/bin/llvm-objdump --version | head -n 2 | tail -n 1
/llvm/bin/llvm-symbolizer --version | head -n 2 | tail -n 1
/llvm/bin/clang-19 --target=x86_64-linux-gnu --sysroot=/sysroot -fuse-ld=lld -o seven /run/seven.c
rc=0; ./seven || rc=$?
[ "$rc" = 7 ] || { echo "the program clang and lld built here returned $rc, not 7"; exit 1; }
echo "clang and lld built a program here; it ran"
/run/hello > /dev/null
echo "release hello ran"
/run/test_release > /dev/null
echo "release test ran"
ASAN_OPTIONS=external_symbolizer_path=/llvm/bin/llvm-symbolizer:detect_leaks=1 /run/test_san > /dev/null
echo "san test ran"
/run/fuzz -seed=1 -runs=200 > fuzz.log 2>&1 || { cat fuzz.log; exit 1; }
grep -q "Done 200 runs" fuzz.log || { cat fuzz.log; exit 1; }
echo "libFuzzer binary ran 200 runs"
SMOKE

begin "in that image: clang and lld build and run a program, the tools start, and the release, san and fuzz programs run"
docker run --rm --pull=never --network none --tmpfs /tmp:exec -v "$llvm:/llvm:ro" -v "$sysroot:/sysroot:ro" -v "$work/run:/run:ro" \
  "$tag" sh /run/smoke.sh > "$work/smoke.log" 2>&1 || fail "the smoke run failed" "$work/smoke.log"
cat "$work/smoke.log"
echo "glibc_only: all passed"
