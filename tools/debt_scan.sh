#!/usr/bin/env bash
# tools/debt_scan.sh JOBS: for the targets of $work/targets.tsv for tools/debt.sh, `rigor-scan structure_scan unit` of every source of the targets (JOBS at a time),
# `structure_scan combine` of each target (JOBS at a time) into $out/modules. A source of $work/taken (tools/debt_reuse.sh) has its
# result and is not scanned; `debt_scan.sh units` only writes the list of the sources, $work/units.tsv (LABEL<TAB>SOURCE, and `generated` after a source
# that tools/debt_targets.sh wrote: it is scanned with RIGOR_SCAN_TYPES, as rules/structure.bzl scans one, which leaves out the bytes of a
# c_embed: the array keeps its size, and the scan does not read each byte). A source that does not scan goes to $work/failed.tsv
# (LABEL<TAB>SOURCE<TAB>the scanner's last line) and out of its target. Reads work, tree, out, cell, programs, resources and sysroot.
# shellcheck disable=SC2154 # work, tree, out, cell, programs, resources and sysroot come from tools/debt.sh
set -euo pipefail
export LC_ALL=C
policy_file=''
if [ "${1:-}" = --policy ]; then policy_file=$2; shift 2; fi
jobs=$1
# Ask rigor itself whether POLICY enables house_rules (a non-empty [global] house_rules list). Unreadable or invalid policy is an error (exit 2).
house_mode=no
house_mode_of() {
  local file=$1 probe code=0 found=0
  [ -n "${programs:-}" ] && [ -x "$programs/rigor" ] || { echo "debt_scan.sh: programs/rigor is required to read --policy" >&2; exit 2; }
  probe=$(mktemp -d "${TMPDIR:-/tmp}/house.XXXXXX")
  mkdir -p "$probe/structure" "$probe/tree"
  printf '{"deps":[],"kind":"c_wasm","label":"//_house_probe:_","schema":1,"srcs":[],"units":[]}\n' > "$probe/structure/probe.json"
  printf '{"every":["//_house_probe:_"],"header_only":[],"modules":["//_house_probe:_"],"built":["//_house_probe:_"]}\n' > "$probe/plan.json"
  cp -- "$file" "$probe/policy.toml" || { rm -rf -- "$probe"; exit 2; }
  printf '{"gate":"structure","inputs":{"plan":"plan.json","policy":"policy.toml","structure":"structure","tree":"tree"},"schema":1}\n' > "$probe/manifest.json"
  "$programs/rigor" judge structure --inputs "$probe/manifest.json" --root "$probe" --out "$probe/out.json" > "$probe/err" 2>&1 || code=$?
  if [ "$code" -gt 1 ]; then cat "$probe/err" >&2; rm -rf -- "$probe"; exit 2; fi
  jq -e '[.findings[] | select(.rule == "policy-module-without-facts" and (.module | contains("//") | not))] | length > 0' "$probe/out.json" > /dev/null || found=$?
  if [ "$found" = 0 ]; then house_mode=yes; elif [ "$found" = 1 ]; then house_mode=no; else rm -rf -- "$probe"; exit 2; fi
  rm -rf -- "$probe"
}
if [ -n "$policy_file" ]; then house_mode_of "$policy_file"; fi
if [ "$jobs" = house-mode ]; then echo "$house_mode"; exit 0; fi
cd "$tree"
mangled() { echo "${1//[\/:]/_}"; }
unit() { # unit LABEL SOURCE GENERATED: one scan; its exit code beside it
  local result
  result="$out/units/$(mangled "$1")/$2.json"
  mkdir -p "${result%/*}"
  local -a compiler extra=()
  mapfile -d '' -t compiler < "$work/compiler"
  if [ "$3" = generated ]; then compiler+=(-DRIGOR_SCAN_TYPES); elif [ "$house_mode" = yes ]; then extra=(--house-rules yes); fi
  "$programs/rigor-scan" structure_scan unit --label "$1" --src "$2" --out "$result" \
    --system-root "$resources/include" --system-root "$sysroot/usr/include" \
    --vendor-marker /art/root/third_party/ --vendor-marker /tree/gate/third_party/ --gate-marker /gate/rt/ --gate-marker /gate/ctest/ \
    --cscan unread --product-cell "$cell" --product-root . "${extra[@]}" -- "${compiler[@]}" > "$result.err" 2>&1
  echo $? > "$result.rc"
}
combine() { # combine LABEL KIND SOURCES DEPS: the facts of one target, from its scans that ended well
  local label=$1 kind=$2 dep source result module
  local -a words=() units=() dependencies sources
  [ -n "$3" ] || return 0
  IFS=, read -ra sources <<< "$3"
  IFS=, read -ra dependencies <<< "${4:-}"
  while IFS= read -r dep; do words+=(--dep "$dep"); done < <(printf '%s\n' "${dependencies[@]}" | awk 'FNR == NR { known[$0] = 1; next } $0 in known' "$work/known" -)
  for source in "${sources[@]}"; do
    result="$out/units/$(mangled "$label")/$source.json"
    if [ "$(< "$result.rc")" = 0 ]; then words+=(--src "$source" --declared "$source"); units+=("$result"); fi
  done
  [ ${#units[@]} -gt 0 ] || return 0
  module="$out/modules/$(mangled "$label").json"
  "$programs/rigor-scan" structure_scan combine --cscan unread --gate-cell gate --product-cell "$cell" --product-root . \
    --label "$label" --kind "$kind" --out "$module" "${words[@]}" "${units[@]}" > "$module.err" 2>&1 ||
    printf '%s\t%s\t%s\n' "$label" "" "combine: $(tail -n 1 "$module.err" | tr '\t' ' ')" > "$module.failed"
}
export house_mode
export -f unit combine mangled
awk -F'\t' '{ n = split($3, sources, ","); for (i = 1; i <= n; i++) print $1 "\t" sources[i] ($5 == "" ? "" : "\t" $5) }' "$work/targets.tsv" > "$work/units.tsv"
[ "$jobs" != units ] || exit 0
# shellcheck disable=SC2016 # the script of bash has its own arguments
awk -F'\t' -v taken="$work/taken" 'BEGIN { while ((getline line < taken) > 0) here[line] = 1 }
  { result = $1; gsub(/[\/:]/, "_", result); if (!((result "/" $2 ".json") in here)) printf "%s%c%s%c%s%c", $1, 0, $2, 0, $3, 0 }' "$work/units.tsv" |
  xargs -0 -r -n 3 -P "$jobs" bash -c 'unit "$1" "$2" "$3"' unit
: > "$work/failed.tsv"
while IFS=$'\t' read -r label source _; do
  result="$out/units/${label//[\/:]/_}/$source.json"
  if [ "$(< "$result.rc")" != 0 ]; then printf '%s\t%s\t%s\n' "$label" "$source" "$(tail -n 1 "$result.err" | tr '\t' ' ')" >> "$work/failed.tsv"; fi
done < "$work/units.tsv"
cut -f1 "$work/units.tsv" | sort -u > "$work/known"
rm -rf -- "$out/modules"
mkdir -p "$out/modules" "$out/units"
# shellcheck disable=SC2016 # the script of bash has its own arguments
awk -F'\t' '{ printf "%s%c%s%c%s%c%s%c", $1, 0, $2, 0, $3, 0, $4, 0 }' "$work/targets.tsv" |
  xargs -0 -r -n 4 -P "$jobs" bash -c 'combine "$@"' combine
while IFS=$'\t' read -r label _; do
  module="$out/modules/${label//[\/:]/_}.json"
  if [ -f "$module.failed" ]; then cat "$module.failed" >> "$work/failed.tsv"; fi
done < "$work/targets.tsv"
