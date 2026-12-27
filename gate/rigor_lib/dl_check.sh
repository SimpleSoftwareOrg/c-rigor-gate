#!/bin/bash
# dl_check.sh NM OUT [TARGET FILE]... : FILE, an archive or object of TARGET, is linked into a program that also links a target with
# system_libs = ["dl"], but TARGET does not declare it. It may not ask for a function that opens other files (docs/toolchain.md, "One part
# as a shared object"; rules/needed.bzl runs it). OUT names the files that were read.
set -euo pipefail
export LC_ALL=C
nm=$1 out=$2 bad=0
shift 2
: > "$out"
while [ $# -gt 0 ]; do
  symbols=$("$nm" --undefined-only --format=just-symbols "$2")
  asked=$(awk '/^(dlopen|dlmopen|dlsym|dlvsym|__libc_dlopen_mode|__libc_dlsym)$/' <<< "$symbols" | sort -u | tr '\n' ' ')
  [ -z "$asked" ] || { echo "dl_check: $1 asks for ${asked% }, and does not declare system_libs = [\"dl\"]" >&2; bad=1; }
  echo "$1" >> "$out"
  shift 2
done
exit "$bad"
