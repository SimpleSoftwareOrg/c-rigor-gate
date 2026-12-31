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
cross='["duplicate-definition", "identifier-collision", "recursion", "indirect-cycle-possible", "platform-asserts-missing", "missing-dep-facts", "policy-module-without-facts", "count-past-room", "count-not-shown", "count-loop-unread", "test-real-clock", "test-sleep"]'
# When tools/debt_near.sh found bodies outside the run, the count rules have a judge run of their own, over these facts too; it keeps only the
# findings of the measured targets, and the run over every target leaves these rules out. It gets no policy: the count rules read none, and a policy
# is checked against whole modules (each of its `callbacks` must name a function of the module), of which debt_near.sh scanned only some files.
apart='[]'
trim='.shared as $shared | .schema = 1 | del(.shared) | .units |= map(del(.declared_types, .house_facts) | .linked |= map($shared.linked[.])
  | .names |= map($shared.names[.] | select(.linkage == "external")))'
trimmed() { local facts; for facts in "$@"; do jq -c "$trim" "$facts" > "$work/trimmed/${facts##*/}"; done; }

# judge RUN LABELS FACTS KEEP: one judge run over the targets of LABELS, their facts in the directory FACTS; writes the findings whose rule is
# (KEEP true) or is not (KEEP false) one of CROSS, or is one of APART (KEEP apart), to RUN/findings. A judge that does not run is said in RUN/stopped.
judge() {
  local run=$1 labels=$2 facts=$3 keep=$4 code=0
  mkdir -p "$run/structure" "$run/tree"
  while IFS= read -r label; do printf '%s\0' "$facts/${label//[\/:]/_}.json"; done < "$labels" > "$run/facts"
  xargs -0 -r cp -l -t "$run/structure" < "$run/facts" 2> /dev/null || xargs -0 -r cp -f -t "$run/structure" < "$run/facts"
  jq -R -s -c 'split("\n") | map(select(length > 0)) | {every: ., header_only: [], modules: ., built: .}' "$labels" > "$run/plan.json"
  if [ -n "$policy" ] && [ "$keep" != apart ]; then cp "$policy" "$run/policy.toml"; else : > "$run/policy.toml"; fi
  echo '{"gate": "structure", "inputs": {"plan": "plan.json", "policy": "policy.toml", "structure": "structure", "tree": "tree"}, "schema": 1}' > "$run/manifest.json"
  "$programs/rigor" judge structure --inputs "$run/manifest.json" --root "$run" --out "$run/out.json" > "$run/said" 2>&1 || code=$?
  if [ "$code" -gt 1 ]; then echo "debt_judge.sh: the judge stopped on ${run##*/}: $(tail -n 1 "$run/said")" > "$run/stopped"; return 0; fi
  jq -R -n '[inputs]' "$work/judged.txt" > "$run/measured.json"
  jq -c --argjson cross "$cross" --argjson apart "$apart" --arg keep "$keep" --slurpfile measured "$run/measured.json" --arg tree "$work/tree/" '
    def one_of($rules): .rule as $rule | $rules | index($rule) != null;
    .findings[]
    | select(if $keep == "apart" then one_of($apart) and (.module as $module | $measured[0] | index($module) != null)
        elif $keep == "true" then one_of($cross) and (one_of($apart) | not) else one_of($cross) | not end)
    | walk(if type == "string" then split($tree) | join("") else . end)' "$run/out.json" > "$run/findings"
}

cut -f1 | while IFS= read -r label; do
  if [ -f "$work/tree/$out/modules/${label//[\/:]/_}.json" ]; then echo "$label"; fi
done > "$work/judged.txt"
runs=$work/runs
rm -rf -- "$runs" "$work/trimmed" "$work/counted.txt" "$work"/batch.*
mkdir -p "$work/trimmed"
near=$tree/$out/near/modules
if [ -s "$work/near/targets.tsv" ]; then apart='["count-past-room", "count-not-shown", "count-loop-unread"]'; fi
export policy trim cross apart
export -f judge trimmed
awk -v limit="$batch" -v prefix="$work/batch" -f "$(dirname "$0")/debt_batches.awk" "$work/judged.txt"
# shellcheck disable=SC2016 # the script of bash has its own arguments
while IFS= read -r label; do printf '%s\0' "$work/tree/$out/modules/${label//[\/:]/_}.json"; done < "$work/judged.txt" |
  xargs -0 -r -n 16 -P "$jobs" bash -euo pipefail -c 'trimmed "$@"' trimmed
if [ -s "$work/near/targets.tsv" ]; then
  find "$near" -name '*.json' -type f -print0 | xargs -0 -r -n 16 -P "$jobs" bash -euo pipefail -c 'trimmed "$@"' trimmed
  { cat "$work/judged.txt"; cut -f1 "$work/near/targets.tsv"; } | while IFS= read -r label; do
    if [ -f "$work/trimmed/${label//[\/:]/_}.json" ]; then echo "$label"; fi
  done > "$work/counted.txt"
fi
# The run over every target is the longest: it starts first. The findings are printed in the order of the runs, whatever ended first.
{
  if [ -s "$work/judged.txt" ]; then printf '%s\0' "$runs/whole" "$work/judged.txt" "$work/trimmed" true; fi
  if [ -s "$work/counted.txt" ]; then printf '%s\0' "$runs/counts" "$work/counted.txt" "$work/trimmed" apart; fi
  for labels in "$work"/batch.*; do
    if [ -e "$labels" ]; then printf '%s\0' "$runs/${labels##*.}" "$labels" "$work/tree/$out/modules" false; fi
  done
} > "$work/judge_runs"
# shellcheck disable=SC2016 # the script of bash has its own arguments
xargs -0 -r -n 4 -P "$jobs" bash -euo pipefail -c 'judge "$@"' judge < "$work/judge_runs" || exit 2
# A binary whose closure has a library outside the run (near.tsv): that library may read rt/platform.h, so platform-asserts-missing is not
# decided here. The finding stays as information, and a run that measures the whole closure decides it.
undecided='FILENAME == ARGV[1] { outside[$1] = 1; next }
  { label[++count] = $1; binary[$1] = $2 == "c_binary"; deps[$1] = $4; measured[$1] = 1 }
  END {
    for (i = 1; i <= count; i++) {
      if (!binary[label[i]]) continue
      split("", seen); split("", wait); last = 1; wait[1] = label[i]; seen[label[i]] = 1; open = 0
      while (last > 0 && !open) {
        n = split(deps[wait[last--]], dep, ",")
        for (j = 1; j <= n; j++) {
          if ((dep[j] in outside) && !(dep[j] in measured)) open = 1
          if ((dep[j] in measured) && !(dep[j] in seen)) { seen[dep[j]] = 1; wait[++last] = dep[j] }
        }
      }
      if (open) print label[i]
    }
  }'
if [ -s "$work/near.tsv" ] && [ -f "$runs/whole/findings" ] && grep -q '"platform-asserts-missing"' "$runs/whole/findings"; then
  awk -F'\t' "$undecided" "$work/near.tsv" "$work/targets.tsv" | jq -R -n '[inputs]' > "$work/undecided.json"
  jq -c --slurpfile open "$work/undecided.json" 'if .rule == "platform-asserts-missing" and (.module as $module | $open[0] | index($module) != null)
    then .severity = "info" | .why = "a dependency is outside the run" else . end' "$runs/whole/findings" > "$runs/whole/decided"
  mv -f -- "$runs/whole/decided" "$runs/whole/findings"
fi
for run in "$runs"/[0-9]* "$runs/whole" "$runs/counts"; do
  [ -d "$run" ] || continue
  if [ -f "$run/stopped" ]; then cat "$run/stopped" >&2; exit 2; fi
  cat "$run/findings"
done
jq -R -c 'split("\t") | {rule: "unit-not-scanned", severity: "error", module: .[0], file: .[1], detail: .[2]}' "$work/failed.tsv"
