#!/bin/bash
# dl_check.sh NM OUT [TARGET FILE]... : FILE, an archive or object of TARGET, is linked into a program, and TARGET does not declare
# system_libs = ["dl"]. It may not ask for a function that opens other files, under no version of its name and not weakly
# (docs/toolchain.md, "One part as a shared object"; rules/needed.bzl runs it). OUT names the files that were read.
set -euo pipefail
shopt -s inherit_errexit # a tool that dies inside $(...) ends the check
export LC_ALL=C
nm=$1 out=$2 bad=0
shift 2
names='^(dlopen|dlmopen|dlsym|dlvsym|_dl_.*|__libc_dl.*)$'
asked() { # asked FILE...: which of these names the files ask for
  local symbols
  symbols=$("$nm" --undefined-only --format=just-symbols "$@")
  awk -v names="$names" '{ sub(/@.*/, "") } $0 ~ names' <<< "$symbols" | sort -u | tr '\n' ' '
}
targets=() files=()
while [ $# -gt 0 ]; do targets+=("$1") files+=("$2"); shift 2; done
if [ "${#files[@]}" -gt 0 ]; then
  found=$(asked "${files[@]}") # one call for all: nearly every program ends here
  if [ -n "$found" ]; then
    for at in "${!files[@]}"; do
      found=$(asked "${files[at]}")
      [ -z "$found" ] || { echo "dl_check: ${targets[at]} asks for ${found% }, and does not declare system_libs = [\"dl\"]" >&2; bad=1; }
    done
    [ "$bad" = 1 ] || { echo "dl_check: the files ask for a name that none of them asks for alone" >&2; bad=1; }
  fi
fi
printf '%s\n' "${targets[@]+"${targets[@]}"}" > "$out"
exit "$bad"
