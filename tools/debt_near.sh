#!/usr/bin/env bash
# tools/debt_near.sh JOBS: for tools/debt.sh, the bodies outside the run that the count rules (docs/structure.md, 2c) ask for. A loop over a filled
# list asks whether the function that fills it stops at the room, and that function can be in a package that the run does not measure. Reads the
# facts in $work/tree/$out/modules and $work/near.tsv (LABEL<TAB>PACKAGE<TAB>SRCS of each c_library that the run depends on and does not measure),
# scans the sources that hold the functions asked for, and then those that these ask for, until none is left. The facts go to
# $work/tree/$out/near/modules, a scan that fails to $work/failed.tsv. A run that measures all its dependencies does nothing here.
# shellcheck disable=SC2154 # work, tree, out, cell, programs, resources and sysroot come from tools/debt.sh
set -euo pipefail
export LC_ALL=C
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
jobs=$1 near=$work/near
rm -rf -- "$near" "$tree/$out/near"
[ -s "$work/near.tsv" ] || exit 0
mkdir -p "$near" "$tree/$out/near/modules"
cp "$work/compiler" "$near/compiler"
: > "$near/targets.tsv"
: > "$near/searched"

# The functions asked for: those of the loops, and those that their bodies hand the room on to. What has no body in the facts is printed.
asked='reduce inputs as $facts ({};
    reduce ($facts | .kind as $kind | .units[].functions[] | {key, tested: ($kind == "c_test" or $kind == "c_fuzz"),
      loops: [.count_loops // [] | .[] | select(.kind == "call" or .kind == "signed").to],
      results: [.count_results // [] | .[] | select(.kind == "call" or .kind == "signed").to]}) as $one (.; .[$one.key] += [$one]))
  | . as $known
  | {found: {}, next: ([$known[][] | select(.tested | not).loops[]] | unique)}
  | until(.next == []; (reduce .next[] as $name (.found; .[$name] = true)) as $found
      | {found: $found, next: ([.next[] as $name | $known[$name] // [] | .[].results[]] | unique | map(select($found[.] | not)))})
  | .found | keys[] | select($known[.] == null and (startswith("static:") | not))'

# files_of LINE: LABEL<TAB>FILE for each source of a line of near.tsv
files_of() {
  local label package srcs item file
  local -a items
  while IFS=$'\t' read -r label package srcs; do
    IFS=, read -ra items <<< "$srcs"
    for item in "${items[@]}"; do
      while IFS= read -r file; do case $file in *.c) printf '%s\t%s\n' "$label" "$file" ;; esac; done < <(compgen -G "$package/${item#glob:}" || true)
    done
  done
}
cd "$tree"
files_of < "$work/near.tsv" | sort -u > "$near/files.tsv"
cut -f2 "$near/files.tsv" | sort -u > "$near/files"

# holders PATTERN: the files of the dependencies that PATTERN, with NAME for the function, matches
holders() { tr '\n' '\0' < "$near/files" | xargs -0 -r grep -lE -- "${1//NAME/$name}" || true; }
while :; do
  find "$out/modules" "$out/near/modules" -name '*.json' -type f | sort | tr '\n' '\0' | xargs -0 -r cat | jq -n -r "$asked" |
    sort | comm -23 - "$near/searched" > "$near/names"
  [ -s "$near/names" ] || break
  while IFS= read -r name; do
    found=$(holders "^[A-Za-z_].*\\bNAME\\(")
    [ -n "$found" ] || found=$(holders "\\bNAME\\(")
    printf '%s\n' "$found"
  done < "$near/names" | sort -u | awk -F'\t' 'FNR == NR { wanted[$0] = 1; next } $2 in wanted' - "$near/files.tsv" > "$near/more.tsv"
  sort -u -o "$near/searched" "$near/searched" "$near/names"
  if [ -f "$near/units.tsv" ]; then awk -F'\t' '{ result = $1; gsub(/[\/:]/, "_", result); print result "/" $2 ".json" }' "$near/units.tsv" > "$near/taken"; fi
  awk -F'\t' '{ n = split($3, sources, ","); for (i = 1; i <= n; i++) print $1 "\t" sources[i] }' "$near/targets.tsv" | sort -u - "$near/more.tsv" |
    awk -F'\t' '$1 != label { if (label != "") print label "\tc_library\t" sources "\t"; label = $1; sources = $2; next } { sources = sources "," $2 }
      END { if (label != "") print label "\tc_library\t" sources "\t" }' > "$near/targets.new"
  mv -f -- "$near/targets.new" "$near/targets.tsv"
  work=$near out=$out/near "$here/debt_scan.sh" ${policy:+--policy "$policy"} "$jobs"
done
if [ -s "$near/failed.tsv" ]; then cat "$near/failed.tsv" >> "$work/failed.tsv"; fi
