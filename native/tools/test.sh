#!/bin/sh
# Run every test of a build directory made by native/tools/cc_build.sh:  native/tools/test.sh OUT_DIR
# or one of its four parts, which together are the whole run, each test in exactly one part (native.yml runs each part of each build as a job):
#   native/tools/test.sh OUT_DIR --part N           1: the readers, vectors, modules, each file of cases (replay check), the cases of judges and commands;
#                                                   2: the cases of the generators and the scanners, their random changes, and random C programs (tests/scan/shapes);
#                                                   3: the grade driver with a stand-in for Buck2; 4: judge_scale and the scripts of one build
# or only some, named as native/modules names them (unit:NAME, cases:COLLECTION/NAME or COLLECTION/*, script:NAME):
#   native/tools/test.sh OUT_DIR --only TEST...     for example --only $(native/tools/modules tests $(native/tools/modules affected -)); docs/modules.md
# Every part runs even when an earlier one failed (native/tools/coverage.sh needs them all); the exit code is 1 when any failed.
# OUT_DIR/mode says which build it is (release or san, with the trace shims or without), so that a part runs only on its build:
# a release build without the shims (CC_BUILD_TRACE=0) runs no part of a san build, and says which of its own it did not run.
set -eu
out="$1"
shift
here="$(cd "$(dirname "$0")/.." && pwd)"
if [ "${1:-}" = --only ]; then
  shift
  exec "$here/tools/test_only" "$out" "$@"
fi
part=all
if [ "${1:-}" = --part ]; then
  part="${2:-}"
  case "$part" in
    1 | 2 | 3 | 4) ;;
    *) echo "test.sh: --part wants 1, 2, 3 or 4" >&2; exit 2 ;;
  esac
fi
mode="" trace=""
[ ! -r "$out/mode" ] || read -r mode trace < "$out/mode"
case "$mode $trace" in
  "release 1" | "release 0" | "san 0") ;;
  *) echo "test.sh: $out/mode does not say release 1, release 0 or san 0; build with native/tools/cc_build.sh" >&2; exit 2 ;;
esac
in_part() { [ "$part" = all ] || [ "$part" = "$1" ]; }
code=0
if in_part 1; then
  (cd "$here/tests" && sha256sum -c --quiet vectors.sums)
  "$here/tools/modules" check
  "$here/tests/replay" check "$here"/tests/cases/*/*.cases
  modules_tap=$("$here/tools/modules_test") || { echo "$modules_tap" | grep -v "^ok"; exit 1; }
  "$out/catalog_cases" "$here/scan/catalog_tests" > "$out/catalog_cases.tap" || { grep -v "^ok" "$out/catalog_cases.tap"; exit 1; }
  "$here/scan/catalog_tests/compile_check"
  "$out/wiring_cases" "$here/scan/wiring_tests" > "$out/wiring_cases.tap" || { grep -v "^ok" "$out/wiring_cases.tap"; exit 1; }
  "$here/scan/wiring_tests/compile_check"
  # shellcheck disable=SC2016 # the script of sh has its own variables
  printf '%s\n' "$out"/*_test | xargs -P "${JOBS:-6}" -I '{}' sh -c 'code=0; said="$("$1" "$2" 2>&1)" || code=$?; echo "== $(basename "$1")
$said"; exit "$code"' sh '{}' "$here/tests"
  "$out/scopes_cases" "$here/scopes_test/cases" > "$out/scopes_cases.tap" || { grep -v "^ok" "$out/scopes_cases.tap"; exit 1; }
  "$out/events_cases" "$here/events_test/cases" > "$out/events_cases.tap" || { grep -v "^ok" "$out/events_cases.tap"; exit 1; }
  prove "$here/tests/judge_archives" "$here/tests/catalog_compile"
  prove -j 2 "$here/tests/replay_test" "$here/tests/oracle/run" "$here/tests/command/explain_rules" :: "$out" &
  beside=$!
  prove -j 2 -e "$here/tests/command/real_signer $out" "$here"/tests/cases/command/*.cases &
  signer=$!
  steps=$("$here/tests/command/same_steps" "$here/tests/command/steps" "$here"/tests/cases/command/*.cases 2>&1) || { echo "$steps" | grep -v '^ok'; code=1; }
  # shellcheck disable=SC2046 # the largest first, so that the last one does not run alone; the names have no space
  prove -j "${JOBS:-6}" -e "$here/tests/replay $out" $(ls -S "$here"/tests/cases/judge/*.cases "$here"/tests/cases/command/*.cases) || code=1
  wait "$beside" || code=1
  wait "$signer" || code=1
  "$here/generate/event_glue_tests/run" "$out" > "$out/event_glue_tests.tap" || { grep -v "^ok" "$out/event_glue_tests.tap"; code=1; }
fi
tools=$(mktemp)
trap 'rm -f "$tools"' EXIT
beside=""
if in_part 2; then
  { # the generators and the scanners beside the programs of part 3, which use one processor
    # shellcheck disable=SC2046
    prove -j 2 -e "$here/tests/replay $out" $(ls -S "$here"/tests/cases/tool/*.cases "$here"/tests/cases/scan/*.cases) &&
      "$here/tests/changed" "$out" "$here"/tests/cases/tool/*.cases "$here"/tests/cases/scan/*.cases &&
      "$here/tests/scan/shapes" "$out" &&
      prove "$here/tests/scan/near_bodies" :: "$out"
  } > "$tools" 2>&1 &
  beside=$!
fi
if in_part 3; then
  prove "$here/tests/grade_faults" "$here/tests/lane_faults" "$here/tests/grade_choices" "$here/tests/grade_runs" :: "$out" || code=1
fi
if [ -n "$beside" ]; then
  wait "$beside" || code=1
  cat "$tools"
fi
if in_part 4; then
  if [ "$mode" = release ]; then # the sanitizers do not go with it
    prove "$here/tests/judge_scale" "$here/tests/many_sources" "$here/tests/scan/list_cost" :: "$out" || code=1
  fi
  "$here/tools/test_only" "$out" script:trace_test script:grade_looks script:judge_looks script:arena_poison script:debt_generated || code=1
fi
[ "$code" = 0 ]
