#!/bin/sh
# Tests for tools/testtime/until.sh (POSIX sh, no real clock).
set -eu

here="$(cd "$(dirname "$0")" && pwd)"
# shellcheck source=tools/testtime/until.sh
. "$here/until.sh"

scratch="$(mktemp -d "${TMPDIR:-/tmp}/until_test.XXXXXX")"
failures=0

check() {
  if "$2" "$3"; then
    echo "ok: $1"
  else
    echo "FAIL: $1" >&2
    failures=$((failures + 1))
  fi
}

count_file="$scratch/count"
succeeds_on_third() {
  count=0
  [ ! -f "$count_file" ] || read -r count < "$count_file"
  count=$((count + 1))
  printf '%s\n' "$count" > "$count_file"
  [ "$count" -ge 3 ]
}

never_holds() {
  return 1
}

matches_spaced() {
  [ "$1" = "two words" ]
}

# 1. Succeeds immediately on the first try.
check_immediate() {
  until_holds --tries 5 --pause 0 true
}
check "succeeds immediately" check_immediate ""

# 2. Succeeds on the third try and stops right there.
check_third() {
  : > "$count_file"
  until_holds --tries 5 --pause 0 succeeds_on_third
  code=$?
  read -r count < "$count_file"
  [ "$code" -eq 0 ] && [ "$count" -eq 3 ]
}
check "succeeds after three tries" check_third ""

# 3. Returns 1 when tries run out.
check_exhausted() {
  code=0
  until_holds --tries 4 --pause 0 never_holds || code=$?
  [ "$code" -eq 1 ]
}
check "returns 1 when tries run out" check_exhausted ""

# 4. Preserves arguments with spaces and supports --.
check_args() {
  until_holds --tries 2 --pause 0 -- matches_spaced "two words"
}
check "preserves arguments with spaces" check_args ""

# 5. Rejects invalid usage with exit 2.
check_bad_usage() {
  for bad in \
    "" \
    "--tries" \
    "--tries 0 true" \
    "--tries abc true" \
    "--pause" \
    "--pause bad true" \
    "--unknown true"
  do
    code=0
    # shellcheck disable=SC2086
    until_holds $bad || code=$?
    [ "$code" -eq 2 ] || return 1
  done
  return 0
}
check "rejects bad usage with status 2" check_bad_usage ""

# 6. Counts exact number of attempts when exhausted (no off-by-one).
check_exact_count() {
  printf '0\n' > "$count_file"
  code=0
  until_holds --tries 2 --pause 0 succeeds_on_third || code=$?
  read -r count < "$count_file"
  [ "$code" -eq 1 ] && [ "$count" -eq 2 ]
}
check "attempts exact try count when exhausted" check_exact_count ""

# 7. Also fails cleanly under a non-zero pause (wait exercises the sleep path once).
check_nonzero_pause() {
  printf '1\n' > "$count_file"
  until_holds --tries 3 --pause 0.01 succeeds_on_third
}
check "works with a fractional pause" check_nonzero_pause ""

if [ "$failures" -ne 0 ]; then
  echo "until_test.sh: $failures failures" >&2
  exit 1
fi
echo "until_test.sh: all checks passed"
