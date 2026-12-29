#!/bin/bash
set -euo pipefail
here=$(cd "$(dirname "$(realpath "$0")")" && pwd)
root=$(cd "$here/.." && pwd)
out=${1:-.out/build}
case "$out" in /*) ;; *) out="$root/$out" ;; esac
if [ ! -x "$out/rigor" ] || [ ! -x "$out/rigor-scan" ]; then
  (cd "$root" && native/tools/cc_build.sh release "$out")
fi
export RIGOR_OUT=$out
exec bash "$here/explain_cost/self-test" "$out"