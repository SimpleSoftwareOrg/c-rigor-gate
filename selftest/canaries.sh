#!/usr/bin/env bash
# The canary pack (T018, backlog B6): every known cheat must still be red in the assembled gate.
# Each canaries/<id>/ is graded through `rigor grade` (real clone, Buck2 on RE) and must FAIL in exactly
# the gate and rule named in its expect.json. Needs bash, git, jq, prove and tools/buck2.
# Usage: selftest/canaries.sh [--jobs N] [--only ID]... [--select FILE] [--uncached ID] [--keep] [--tier merge|nightly] (merge by default)
#        selftest/canaries.sh --part N [--jobs N]: one of the hosted parts, 1 to `parts` below: control, and the canaries whose part file
#        says N (docs/canaries.md, "The hosted parts")
set -uo pipefail
parts=4
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$root"
export TMPDIR="${TMPDIR:-/var/tmp}"
args=("$@")
for ((at = 0; at < ${#args[@]}; at++)); do
  [ "${args[at]}" != --part ] || [[ ${args[at + 1]:-} =~ ^[1-9][0-9]*$ && ${args[at + 1]} -le $parts ]] \
    || { echo "selftest/canaries.sh: --part wants 1 to $parts" >&2; exit 2; }
done
started="$(date +%s)"
GATE="$root" selftest/canary/pack "$@"
code=$?
echo "selftest/canaries.sh: exit $code after $(( $(date +%s) - started ))s"
exit "$code"
