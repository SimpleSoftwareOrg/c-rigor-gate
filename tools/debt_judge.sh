#!/usr/bin/env bash
# tools/debt_judge.sh BATCH POLICY JOBS < TARGETS: for tools/debt.sh, `rigor judge structure` over the combined targets with POLICY (or an empty
# policy). The rules of one target are judged in runs (tools/debt_batches.awk) of at most BATCH targets unless one package has more; a run
# never splits a package, and each directory of the second level (lib/fmt) starts a new run. The rules across targets (CROSS below) are
# judged once more over every target together, with each target's facts trimmed to what those rules read: no `declared_types`, and only
# the external `names`, written into the units (schema 1). JOBS runs, or trims of facts, go at a time. Prints every finding as a JSON line, its paths
# from the root of the tree (a generated header: buck-out/v2/gen/CELL/gen/...), and a finding `unit-not-scanned` for each line of $work/failed.tsv.
# Reads work, out and programs. A judge that does not run stops it (exit 2).
# shellcheck disable=SC2154 # work, tree, out, cell, programs, resources and sysroot come from tools/debt.sh
set -euo pipefail
export LC_ALL=C
batch=$1 policy=$2 jobs=$3
cross='["duplicate-definition", "identifier-collision", "recursion", "indirect-cycle-possible", "platform-asserts-missing", "missing-dep-facts", "policy-module-without-facts"]'
trim='.shared as $shared | .schema = 1 | del(.shared) | .units |= map(del(.declared_types) | .linked |= map($shared.linked[.])
  | .names |= map($shared.names[.] | select(.linkage == "external")))'
trimmed() { local facts; for facts in "$@"; do jq -c "$trim" "$facts" > "$work/trimmed/${facts##*/}"; done; }

# judge RUN LABELS FACTS KEEP: one judge run over the targets of LABELS, their facts in the directory FACTS; writes the findings whose rule is
# (KEEP true) or is not (KEEP false) one of CROSS to RUN/findings. A judge that does not run is said in RUN/stopped.
judge() {
  local run=$1 labels=$2 facts=$3 keep=$4 code=0
  mkdir -p "$run/structure" "$run/tree"
  while IFS= read -r label; do printf '%s\0' "$facts/${label//[\/:]/_}.json"; done < "$labels" > "$run/facts"
  xargs -0 -r cp -l -t "$run/structure" < "$run/facts" 2> /dev/null || xargs -0 -r cp -f -t "$run/structure" < "$run/facts"
  jq -R -s -c 'split("\n") | map(select(length > 0)) | {every: ., header_only: [], modules: ., built: .}' "$labels" > "$run/plan.json"
  if [ -n "$policy" ]; then cp "$policy" "$run/policy.toml"; else : > "$run/policy.toml"; fi
  echo '{"gate": "structure", "inputs": {"plan": "plan.json", "policy": "policy.toml", "structure": "structure", "tree": "tree"}, "schema": 1}' > "$run/manifest.json"
  "$programs/rigor" judge structure --inputs "$run/manifest.json" --root "$run" --out "$run/out.json" > "$run/said" 2>&1 || code=$?
  if [ "$code" -gt 1 ]; then echo "debt_judge.sh: the judge stopped on ${run##*/}: $(tail -n 1 "$run/said")" > "$run/stopped"; return 0; fi
  jq -c --argjson cross "$cross" --argjson keep "$keep" --arg tree "$work/tree/" '.findings[]
    | select((.rule as $rule | $cross | index($rule) != null) == $keep)
    | walk(if type == "string" then split($tree) | join("") else . end)' "$run/out.json" > "$run/findings"
}

cut -f1 | while IFS= read -r label; do
  if [ -f "$work/tree/$out/modules/${label//[\/:]/_}.json" ]; then echo "$label"; fi
done > "$work/judged.txt"
runs=$work/runs
rm -rf -- "$runs" "$work/trimmed" "$work"/batch.*
mkdir -p "$work/trimmed"
export policy trim cross
export -f judge trimmed
awk -v limit="$batch" -v prefix="$work/batch" -f "$(dirname "$0")/debt_batches.awk" "$work/judged.txt"
# shellcheck disable=SC2016 # the script of bash has its own arguments
while IFS= read -r label; do printf '%s\0' "$work/tree/$out/modules/${label//[\/:]/_}.json"; done < "$work/judged.txt" |
  xargs -0 -r -n 16 -P "$jobs" bash -euo pipefail -c 'trimmed "$@"' trimmed
# The run over every target is the longest: it starts first. The findings are printed in the order of the runs, whatever ended first.
{
  if [ -s "$work/judged.txt" ]; then printf '%s\0' "$runs/whole" "$work/judged.txt" "$work/trimmed" true; fi
  for labels in "$work"/batch.*; do
    if [ -e "$labels" ]; then printf '%s\0' "$runs/${labels##*.}" "$labels" "$work/tree/$out/modules" false; fi
  done
} > "$work/judge_runs"
# shellcheck disable=SC2016 # the script of bash has its own arguments
xargs -0 -r -n 4 -P "$jobs" bash -euo pipefail -c 'judge "$@"' judge < "$work/judge_runs" || exit 2
for run in "$runs"/[0-9]* "$runs/whole"; do
  [ -d "$run" ] || continue
  if [ -f "$run/stopped" ]; then cat "$run/stopped" >&2; exit 2; fi
  cat "$run/findings"
done
jq -R -c 'split("\t") | {rule: "unit-not-scanned", severity: "error", module: .[0], file: .[1], detail: .[2]}' "$work/failed.tsv"
