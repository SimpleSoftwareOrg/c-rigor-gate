#!/usr/bin/env bash
# tools/debt_tree.sh, read by tools/debt.sh and tools/catalogs.sh with `.`: the programs, clang and the sysroot of the environment, the work directory
# (removed at the end without --work) and in it the tree that the scans read, and the compiler with the release flags of rules/c.bzl. Reads the
# variables work and cell and the function stop; sets root, cell, gate_dir, programs, clang, sysroot, resources, keep, work, tree, out, headers and compiler.
# shellcheck shell=bash disable=SC2034 # the script that reads this file uses them
root=$(pwd)
cell=${cell:-$(basename "$root")}
gate_dir=$(realpath -e -- "${RIGOR_GATE_DIR:?set RIGOR_GATE_DIR to a gate checkout}")
programs=$(realpath -e -- "${RIGOR_PROGRAMS:-$gate_dir/out/release}")
clang=$(realpath -e -- "${RIGOR_CLANG:?set RIGOR_CLANG to the pinned clang}")
sysroot=$(realpath -e -- "${RIGOR_SYSROOT:?set RIGOR_SYSROOT to the pinned sysroot}")
for program in rigor rigor-scan bin2c; do [ -x "$programs/$program" ] || stop "no $programs/$program: run native/tools/cc_build.sh release in the gate"; done
grep -q 'clang version 19\.1\.7' < <("$clang" --version) || stop "$clang is not clang 19.1.7"
resources=$("$clang" -print-resource-dir)
keep=$work
if [ -z "$work" ]; then work=$(mktemp -d "${TMPDIR:-/tmp}/debt.XXXXXX"); work=$(realpath -e -- "$work"); fi
cleanup() { if [ -z "$keep" ]; then rm -rf -- "$work"; fi; }
trap cleanup EXIT
tree=$work/tree out=buck-out/v2/gen/$cell
mkdir -p "$tree/buck-out/v2/gen/$cell" "$tree/buck-out/v2/art/root/third_party"
for entry in "$root"/* "$root"/.[!.]*; do
  name=${entry##*/}
  case $name in gate | buck-out | .git | '.[!.]*') ;; *) [ -e "$tree/$name" ] || ln -s "$entry" "$tree/$name" ;; esac
done
ln -sfn "$gate_dir" "$tree/gate"
# rt/ and ctest/ are read from header trees like Buck2's, a link for each file: there the scanner knows them as the gate's (docs/conv.md), by the
# names a grade gives them, and `..` leads to no file of the product.
headers="$tree/buck-out/v2/gen/gate"
for own in rt ctest; do
  rm -rf -- "$headers/$own"
  mkdir -p "$headers/$own/__${own}__/buck-headers"
  cp -rs -- "$gate_dir/$own" "$headers/$own/__${own}__/buck-headers/$own"
done
if [ -n "${RIGOR_MBEDTLS:-}" ]; then ln -sfn "$(realpath -e -- "$RIGOR_MBEDTLS")" "$tree/buck-out/v2/art/root/third_party/mbedtls"; fi

# The flags: the release mode of rules/c.bzl (its sealed lists and the release compile), never -Werror for a scan.
flags_of() { # flags_of LIST: the quoted words of `LIST = [` ... `]` in rules/c.bzl
  awk -v list="$1" '$0 ~ "^" list " = \\[" { inside = 1; next } inside && /^\]$/ { exit } inside' "$gate_dir/rules/c.bzl" |
    grep -o '"[^"]*"' | tr -d '"'
}
mapfile -t sealed < <(flags_of _SEALED_HEAD; flags_of _SEALED_TAIL | grep '^-' | grep -vF '{0}')
mapfile -t banned < <(flags_of _SEALED_TAIL | grep '^__builtin')
[ ${#sealed[@]} -ge 14 ] && [ ${#banned[@]} -ge 1 ] || stop "rules/c.bzl has no sealed flag lists this tool can read"
if ! grep -qxF '_RELEASE_COMPILE = ["-O2"] + _HARDENED_RELEASE' "$gate_dir/rules/c.bzl" ||
  ! grep -qxF '_HARDENED_RELEASE = ["-ftrivial-auto-var-init=zero", _STRICT_FLEX, _BYTE_MEMORY, _ROUND_EACH]' "$gate_dir/rules/c.bzl" ||
  ! grep -qxF '_BYTE_MEMORY = "-fno-strict-aliasing"' "$gate_dir/rules/c.bzl" ||
  ! grep -qxF '_ROUND_EACH = "-ffp-contract=off"' "$gate_dir/rules/c.bzl" ||
  ! grep -qxF '_STRICT_FLEX = "-fstrict-flex-arrays=3"' "$gate_dir/rules/c.bzl"; then
  stop "rules/c.bzl has another release compile"
fi
flags=(-O2 -ftrivial-auto-var-init=zero -fstrict-flex-arrays=3 -fno-strict-aliasing -ffp-contract=off -Wframe-larger-than=512)
for flag in "${sealed[@]}"; do [ "$flag" = -Werror ] || flags+=("$flag"); done
for name in "${banned[@]}"; do flags+=("-D$name(...)=$name(c_rigor_gate_bans_$name)"); done
compiler=("$clang" --target=x86_64-unknown-linux-gnu -nostdinc -fdebug-compilation-dir=. "-resource-dir=$resources" -isystem "$resources/include"
  -isystem "$sysroot/usr/include/x86_64-linux-gnu" -isystem "$sysroot/usr/include" "${flags[@]}" -I"$tree"
  -I"$headers/rt/__rt__/buck-headers" -I"$headers/ctest/__ctest__/buck-headers" -I"$tree/gate" -I"$tree/$out/gen"
  -I"$tree/buck-out/v2/art/root/third_party/mbedtls/include" -I"$tree/gate/third_party/mbedtls" -I"$tree/gate/third_party/tls_peer"
  '-DMBEDTLS_CONFIG_FILE="gate_mbedtls_config.h"')

