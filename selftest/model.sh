#!/usr/bin/env bash
# Self-test of c_model (#858, docs/model.md): the rule and the gate's runner on the fixtures of selftest/model. A lock for two parties is
# proved, and with a lost update it is violated with the shortest trace; a small grid of two counters is proved, and has one red variant for
# each other verdict and each way to give none. The limits, the same bytes twice, and what the checks of BUCK files and the facts say of the kind.
# Needs bash, jq and tools/buck2. Scratch lives under selftest/scratch_model and $TMPDIR.
# Usage: selftest/model.sh
set -uo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$root"
REL=toolchains//:linux_release
SAN=toolchains//:linux_san
scratch="selftest/scratch_model"
P="//selftest/scratch_model"
out="$(mktemp -d)"
trap 'rm -rf "$scratch" "$out"' EXIT

step=0
fail() { echo "FAIL [$step]: $1" >&2; [ -n "${2:-}" ] && { echo "---- output ----" >&2; tail -n 40 "$2" >&2; }; exit 1; }
begin() { step=$((step + 1)); echo "[$step] $1 (at ${SECONDS}s)"; }
tool() { bash selftest/tool.sh "$@"; }
run() { local log="$1"; shift; tools/buck2 "$@" 2>&1 | sed 's/\x1b\[[0-9;]*m//g' > "$log"; return "${PIPESTATUS[0]}"; }
# build_out VAR PLATFORM TARGET: builds the target, and VAR is its file
build_out() {
  local log="$out/build.log" file
  run "$log" build --target-platforms "$2" "$3" --show-output || fail "$3 does not build" "$log"
  file="$(awk '/buck-out/ {print $2}' "$log" | tail -1)"
  [ -f "$file" ] || fail "no file of $3" "$log"
  printf -v "$1" '%s' "$file"
}
# is_red PLATFORM TARGET TEXT...: the target does not build, and each text is in what Buck2 says
is_red() {
  local plat="$1" target="$2" log="$out/red.log" text; shift 2
  ! run "$log" build --target-platforms "$plat" "$target" || fail "$target builds"
  for text; do grep -qF -- "$text" "$log" || fail "$target is red without: $text" "$log"; done
}
# verdict_is TARGET FILTER: the result of the target answers the filter, in release and in san with the same bytes, and the target is red
verdict_is() {
  local release san
  build_out release "$REL" "$1_results"
  tool holds "$2" "$release" || fail "$1: $(cat "$release")"
  build_out san "$SAN" "$1_results"
  cmp "$release" "$san" || fail "$1: release and san give two results"
  is_red "$REL" "$1" "model: FAILED"
}

rm -rf "$scratch"; mkdir -p "$scratch/grid"
cp -R selftest/model/lock "$scratch/lock"
cp -R selftest/model/lock "$scratch/lost"
sed -i '/if (lock.owner != LOCK_FREE) {/,/^    }$/d' "$scratch/lost/lock.c"
[ "$(diff "$scratch/lock/lock.c" "$scratch/lost/lock.c" | grep -c '^<')" = 4 ] || fail "the lost update is not the lock without its second look"
# grid NAME DEFINE...: a model of the grid with these names defined
echo 'load("@gate//rules:c.bzl", "c_model")' > "$scratch/grid/BUCK"
grid() {
  local name="$1" word; shift
  { for word; do echo "#define ${word/=/ }"; done; cat selftest/model/ring/model.c; } > "$scratch/grid/$name.c"
  echo "c_model(name = \"$name\", srcs = [\"$name.c\"])" >> "$scratch/grid/BUCK"
}
grid good
grid one_state WIDTH=1U HEIGHT=1U
for fault in NEVER_HAPPENS NEVER_CHANGES FIRST_DIFFERS STEP_DIFFERS LOOK_DIFFERS DEADLOCK FINAL ABORTS LEAVES LEAVES_A_PROCESS OVERRUNS SAME_NAMES; do
  grid "${fault,,}" "$fault"
done
grid full WIDTH=1024U HEIGHT=1024U
grid too_many WIDTH=1024U HEIGHT=1025U
grid too_large WIDTH=512U HEIGHT=513U BYTES=256U

# Everything that builds is built at once, so that the steps below wait for one model at a time only where it fails.
for plat in "$REL" "$SAN"; do
  run "$out/warm.log" build --keep-going --target-platforms "$plat" "$P/..." || true
done

begin "the lock is proved, with its states and steps, in release and san, and the test passes"
for plat in "$REL" "$SAN"; do
  build_out proved "$plat" "$P/lock:lock_model"
  tool holds '. == {action: null, depth: 3, limits: {memory: 67108864, states: 1048576}, reason: null, schema: "model-result/1", state: null,
    state_bytes: 3, states: 8, steps: 16, trace: [], verdict: "proved", actions: [{changed: 2, name: "look-a", steps: 3},
    {changed: 2, name: "look-b", steps: 3}, {changed: 3, name: "take-a", steps: 3}, {changed: 3, name: "take-b", steps: 3},
    {changed: 2, name: "leave-a", steps: 2}, {changed: 2, name: "leave-b", steps: 2}]}' "$proved" || fail "the lock in $plat: $(cat "$proved")"
  run "$out/test.log" test --target-platforms "$plat" "$P/lock:lock_model" || fail "the test of the lock in $plat" "$out/test.log"
done

begin "the lock without its second look is violated, with the shortest trace"
verdict_is "$P/lost:lock_model" '.verdict == "violated" and .reason == "the invariant does not hold" and .trace == ["look-a", "look-b", "take-a", "take-b"]
  and .state == "020202"'
is_red "$SAN" "$P/lost:lock_model" "model: FAILED: violated: the invariant does not hold; the actions: look-a look-b take-a take-b"
! run "$out/test.log" test --target-platforms "$REL" "$P/lost:lock_model" || fail "the test of the lost update passes"

begin "a vacuous model, for each of its three reasons"
verdict_is "$P/grid:one_state" '.verdict == "vacuous" and .reason == "only one state" and .states == 1'
verdict_is "$P/grid:never_happens" '.verdict == "vacuous" and .reason == "an action never happened" and .action == "down"'
verdict_is "$P/grid:never_changes" '.verdict == "vacuous" and .reason == "an action never changed a state" and .action == "down"'

begin "a model that keeps something between two calls: in the first state, in a step and in a look"
verdict_is "$P/grid:first_differs" '.verdict == "nondeterministic" and .reason == "two first states" and .trace == []'
verdict_is "$P/grid:step_differs" '.verdict == "nondeterministic" and .reason == "two results of one step" and .trace == ["right", "down"]'
verdict_is "$P/grid:look_differs" '.verdict == "nondeterministic" and .reason == "two answers about one state" and .trace == ["right", "right"]'

begin "a deadlock that the model does not declare; declared as final, the same states are proved"
verdict_is "$P/grid:deadlock" '.verdict == "deadlock" and .trace == ["right", "right"]'
build_out final "$REL" "$P/grid:final"
tool holds '.verdict == "proved" and .states == 12 and .steps == 16' "$final" || fail "the final states: $(cat "$final")"

begin "the limits: 1048576 states are proved, one row more is bounded, and so are 64 MiB of large states"
build_out full "$REL" "$P/grid:full"
tool holds '.verdict == "proved" and .states == 1048576 and .steps == 2097152' "$full" || fail "the full grid: $(cat "$full")"
verdict_is "$P/grid:too_many" '.verdict == "bounded" and .reason == "the limit of states" and .states == 1048576'
verdict_is "$P/grid:too_large" '.verdict == "bounded" and .reason == "the limit of memory" and .states == 262144'

begin "a model that crashes, ends early, writes too far, leaves a process or names two actions alike gives no result at all"
for plat in "$REL" "$SAN"; do
  is_red "$plat" "$P/grid:aborts_results" "model: no verdict: the model ended" "in the step down" "after 3 actions: right right down"
  is_red "$plat" "$P/grid:leaves_results" "model: no verdict: the model ended (status 0) in the step down"
  is_red "$plat" "$P/grid:overruns_results" "the model wrote past the end of the state"
  is_red "$plat" "$P/grid:leaves_a_process_results" "model: no verdict: a process that the model started still runs"
  is_red "$plat" "$P/grid:same_names_results" "two actions have the same name"
done
is_red "$REL" "$P/grid:aborts" "model: no verdict"

begin "two runs of one program give the same bytes"
build_out runner "$REL" //model:run
for name in lost:lock_model grid:good; do
  build_out program "$REL" "$P/${name}__bin"
  for try in 1 2; do "$runner" --model "$program" --out "$out/try$try.json" 2> "$out/try$try.log"; done
  [ -s "$out/try1.json" ] && cmp "$out/try1.json" "$out/try2.json" && cmp "$out/try1.log" "$out/try2.log" || fail "two runs of $name differ"
done

begin "the facts say c_model, and the structure facts c_test"
build_out facts "$REL" "$P/lock:lock_model_facts"
tool holds '.kind == "c_model"' "$facts" || fail "the kind of the facts"
build_out structure "$REL" "$P/lock:lock_model_structure"
tool holds '.kind == "c_test"' "$structure" || fail "the kind of the structure facts"

begin "the check of the BUCK files takes a c_model, and no limit of the product's, nor a dep on one; the macro wants sources"
mkdir -p "$out/tree/lock"
buckfiles() { # buckfiles LINE...: the check of a tree whose one BUCK file is the lock's with these lines behind it
  { cat selftest/model/lock/BUCK; printf '%s\n' "$@"; } > "$out/tree/lock/BUCK"
  gate/rigor buckfiles --root "$out/tree" --out "$out/buckfiles.json" > "$out/buckfiles.log" 2>&1
}
buckfiles || fail "the BUCK file of the lock is refused" "$out/buckfiles.log"
tool holds '.findings == []' "$out/buckfiles.json" || fail "findings for the BUCK file of the lock" "$out/buckfiles.log"
! buckfiles 'c_model(name = "more", srcs = ["model.c"], deps = [":lock"], states = 5)' || fail "a limit of the product's is accepted"
tool holds '[.findings[].rule] == ["bad-argument"]' "$out/buckfiles.json" || fail "the limit is red for another reason" "$out/buckfiles.log"
for name in lock_model lock_model__bin lock_model__facts_unit lock_model_results; do
  ! buckfiles "c_library(name = \"user\", srcs = [\"lock.c\"], deps = [\":$name\"])" || fail "a dep on $name is accepted"
  tool holds '[.findings[].rule] == ["bad-argument"]' "$out/buckfiles.json" || fail "the dep on $name is red for another reason" "$out/buckfiles.log"
done
mkdir -p "$scratch/empty"
printf '%s\n' 'load("@gate//rules:c.bzl", "c_model")' 'c_model(name = "empty")' > "$scratch/empty/BUCK"
is_red "$REL" "$P/empty:empty" "c_model: \`srcs\` must name the model's source files, got none"

echo "elapsed ${SECONDS}s"
echo "model selftest: all $step steps passed"
