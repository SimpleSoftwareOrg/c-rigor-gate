#!/usr/bin/env bash
# The event catalogs of a product checkout against their lock files and against those of a base commit, without Buck2 (docs/catalog.md, "Without Buck2").
# Run it from the product's root:
#   RIGOR_GATE_DIR=GATE RIGOR_CLANG=CLANG RIGOR_SYSROOT=ROOT bash tools/catalogs.sh check BASE [OPTION]...
#   ... bash tools/catalogs.sh lock DIRECTORY [OPTION]...     print the lock of the catalog that DIRECTORY defines; it writes no file
#   --names FILE   the tables [systems] and [reserved_names] of the product's catalogs.toml (default: none)
#   --without DIR  a directory of the product whose files are not read, for a tool with a catalog that nobody stores; may be repeated
#   --jobs N       units, scans and compiles at a time (default 3)
#   --cell NAME    the product's cell name (default: the name of the product's directory)
# A catalog is a file NAME.lock outside of tests/ whose text starts with `lock 1 `, and the one C source of its package that defines an `ev_catalog`. Its units are the
# sources, of the library with that source and of those that it depends on, that define a catalog, an entry or a list of fields. Each is preprocessed
# once with the release flags, `rigor-scan catalog_scan` reads them, rules/catalog_compile.sh compiles its check files, and `rigor judge catalog` judges.
# tools/catalog_definitions.awk reads the definitions from the text of every C file outside of tests/: for the judge's rule `catalog-unlisted`, and for
# two rules of this tool: `catalog-spelling`, a definition in a spelling that is not read, and `definition-unlisted`, an entry or a list of fields that no
# catalog reaches. The judge's rule `catalog-cast` needs the scans of the whole product: only a grade has them, and this tool never names it.
# Environment: as tools/debt.sh. Output: `RULE<TAB>CATALOGS<TAB>DETAIL` for each finding (one line for a finding that several catalogs share),
# then a line of counts. Exit 0: no error finding; 1: some;
# 2: the tool could not run.
if [ -z "${BASH_VERSION:-}" ]; then echo "catalogs.sh: run it with bash: bash tools/catalogs.sh check BASE" >&2; exit 2; fi
set -euo pipefail
export LC_ALL=C
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
stop() { echo "catalogs.sh: $1" >&2; exit 2; }
way=${1:-} subject=${2:-}
case $way in check | lock) [ -n "$subject" ] || stop "$way of what?" ;; *) stop "usage: catalogs.sh check BASE | lock DIRECTORY [--names FILE] [--jobs N] [--cell NAME]" ;; esac
shift 2
names='' jobs=3 cell='' work='' withouts=''
while [ $# -gt 0 ]; do
  [ $# -ge 2 ] || stop "$1 has no value"
  case $1 in
    --names) names=$(realpath -e -- "$2") || stop "no names $2" ;;
    --without) [ -d "$2" ] || stop "no directory $2"; withouts+="${2%/}/"$'\n' ;;
    --jobs) jobs=$2 ;;
    --cell) cell=$2 ;;
    *) stop "unknown option $1" ;;
  esac
  shift 2
done
[[ $jobs =~ ^[1-9][0-9]*$ ]] || stop "--jobs takes a positive number"

files() { # files PATTERN...: the product's files outside of tests/ and of each --without; git's own `exclude` loses files beside a pattern with a directory
  git -c core.quotePath=false ls-files --cached --others --exclude-standard -- "$@" | kept
}
kept() { # kept < PATHS: those outside of tests/ and of each --without
  withouts=$withouts awk '
    BEGIN { count = split(ENVIRON["withouts"], without, "\n") }
    /(^|\/)tests\// { next }
    { for (at = 1; at < count; at++) if (index($0, without[at]) == 1) next; print }'
}
base=''
if [ "$way" = check ]; then base=$(git rev-parse --verify --quiet --end-of-options "$subject^{commit}") || stop "no such commit: $subject"; fi
# shellcheck source=tools/debt_tree.sh
. "$here/debt_tree.sh"
judged=$work/judged
mkdir -p "$judged/scans" "$judged/structure" "$judged/gitfacts" "$work/units"

# definitions.tsv: KIND, PATH, LINE, NAME, static or -, and the names in its value
files '*.c' '*.h' > "$work/c_files"
awk -f "$here/catalog_definitions.awk" < "$work/c_files" > "$work/definitions.tsv" || stop "the definitions of the contract cannot be read"

# catalogs.tsv: NAME, LOCK, SOURCE
wanted='*.lock'
if [ "$way" = lock ]; then wanted="${subject%/}/*.lock"; fi
files "$wanted" > "$work/lock_files"
while IFS= read -r lock; do
  [ -e "$lock" ] || continue
  [ ! -L "$lock" ] || stop "$lock is a link; the lock of a catalog is a file"
  directory=${lock%/*}
  [ "$way" = check ] && ! head -c 7 -- "$lock" | grep -q '^lock 1 ' && continue
  mapfile -t sources < <(files "$directory/*.c" "$directory/*/BUCK" | awk '
    /\/BUCK$/ { sub(/BUCK$/, ""); inner[++inners] = $0; next } { source[++sources] = $0 }
    END { for (at = 1; at <= sources; at++) { own = 1; for (to = 1; to <= inners; to++) if (index(source[at], inner[to]) == 1) own = 0; if (own) print source[at] } }')
  if [ ${#sources[@]} -gt 0 ]; then
    mapfile -t sources < <(printf '%s\n' "${sources[@]}" | awk -F'\t' 'FNR == NR { if ($1 == "catalog") defines[$2] = 1; next } $0 in defines' "$work/definitions.tsv" -)
  fi
  [ ${#sources[@]} = 1 ] || stop "$lock: ${#sources[@]} C sources of its package define an ev_catalog, not one"
  name=$(awk 'NR == 1 { print $3 }' "$lock")
  [[ $name =~ ^[a-z][a-z0-9_.]*$ ]] || stop "$lock: its first line names no catalog"
  printf '%s\t%s\t%s\n' "$name" "$lock" "${sources[0]}"
done < "$work/lock_files" > "$work/catalogs.tsv"
twice=$(cut -f2 "$work/catalogs.tsv" | sed 's,/[^/]*$,,' | sort | uniq -d | head -n 1)
[ -z "$twice" ] || stop "$twice has two locks"
twice=$(awk -F'\t' '$1 in lock { print lock[$1] " and " $2 " are both of the catalog " $1; exit } { lock[$1] = $2 }' "$work/catalogs.tsv")
[ -z "$twice" ] || stop "$twice"
if [ "$way" = lock ] && [ ! -s "$work/catalogs.tsv" ]; then stop "$subject has no lock; begin with a file that holds only its first line, lock 1 NAME SCOPE"; fi

# The targets: of the packages of every source with a definition of the contract
awk -F'\t' '$1 ~ /^(catalog|entry|list|fields)$/ && !seen[$2]++ { print $2 }' "$work/definitions.tsv" > "$work/speaking"
files '*/BUCK' | sed 's,/BUCK$,,' | awk 'FNR == NR { package[$0] = 1; next }
  { path = $0; while (sub(/\/[^\/]*$/, "", path)) if (path in package) { if (!(path in seen)) print path; seen[path] = 1; break } }' - "$work/speaking" > "$work/packages"
awk 'FNR == NR { all[$0] = 1; next } { path = $0; while (sub(/\/[^\/]*$/, "", path)) if (path in all) next; print }' "$work/packages" "$work/packages" > "$work/outermost"
export work tree out cell programs resources sysroot jobs
: > "$work/targets.all"
if [ -s "$work/outermost" ]; then
  mapfile -t packages < "$work/outermost"
  "$here/debt_targets.sh" "$tree" "$out" "${packages[@]}" > "$work/targets.all" || stop "the BUCK files cannot be read"
fi
printf '%s\0' "${compiler[@]}" > "$work/compiler"

# units.of: for each catalog its name and one unit a line, over the targets that the library of its source reaches
awk -F'\t' -v speaking="$work/speaking" -v targets="$work/targets.all" '
  function reach(label,    deps, count, at, sources) {
    if (label in seen) return
    seen[label] = 1
    count = split(source_list[label], sources, ",")
    for (at = 1; at <= count; at++) if (sources[at] in speaks) units[sources[at]] = 1
    count = split(dep_list[label], deps, ",")
    for (at = 1; at <= count; at++) if (deps[at] in source_list) reach(deps[at])
  }
  BEGIN {
    while ((getline line < speaking) > 0) speaks[line] = 1
    while ((getline line < targets) > 0) {
      split(line, part, "\t")
      if (part[2] != "c_library") continue
      source_list[part[1]] = part[3]; dep_list[part[1]] = part[4]
      count = split(part[3], sources, ",")
      for (at = 1; at <= count; at++) owner[sources[at]] = part[1]
    }
  }
  {
    delete seen; delete units
    if (!($3 in owner)) { print "catalogs.sh: " $3 " is in no c_library" > "/dev/stderr"; exit 1 }
    reach(owner[$3]); units[$3] = 1
    for (unit in units) print $1 "\t" unit
  }' "$work/catalogs.tsv" | sort > "$work/units.of" || stop "the units of the catalogs cannot be told"

preprocess() { # preprocess UNIT: its text after the preprocessor
  local -a compiler
  mapfile -d '' -t compiler < "$work/compiler"
  local text=$work/units/${1//\//_}
  (cd "$tree" && "${compiler[@]}" -E "$1") > "$text.new" 2> "$text.err" && mv -f -- "$text.new" "$text.i" || echo "$1: $(head -n 1 "$text.err")" >> "$work/unread"
}
scan() { # scan NAME: scan.json, and confirm.json without a finding
  local place=$judged/scans/$1/release unit
  local -a units=()
  mkdir -p "$place" "$work/confirm/$1"
  while IFS= read -r unit; do units+=(--in "$work/units/${unit//\//_}.i"); done < <(awk -F'\t' -v name="$1" '$1 == name { print $2 }' "$work/units.of")
  "$programs/rigor-scan" catalog_scan --name "$1" "${units[@]}" --out "$place/scan.json" --confirm "$work/confirm/$1" 2> "$work/confirm/$1.err" ||
    { echo "$1: $(head -n 1 "$work/confirm/$1.err")" >> "$work/unread"; return 0; }
  [ "$(jq '.findings | length' "$place/scan.json")" = 0 ] || return 0
  BUCK_SCRATCH_PATH=$work/confirm/$1.scratch sh "$gate_dir/rules/catalog_compile.sh" "$place/confirm.json" "$gate_dir/rules/catalog_endian.c" "$clang" \
    --target=x86_64-unknown-linux-gnu -- "$work/confirm/$1" 2> "$work/confirm/$1.err" || echo "$1: $(head -n 1 "$work/confirm/$1.err")" >> "$work/unread"
}
export judged gate_dir clang
export -f preprocess scan
readable() { [ ! -s "$work/unread" ] || { sed 's/^/catalogs.sh: /' "$work/unread" >&2; exit 2; }; }
cut -f2 "$work/units.of" | sort -u | tr '\n' '\0' | xargs -0 -r -n 1 -P "$jobs" bash -euo pipefail -c 'preprocess "$1"' preprocess
readable
cut -f1 "$work/catalogs.tsv" | tr '\n' '\0' | xargs -0 -r -n 1 -P "$jobs" bash -euo pipefail -c 'scan "$1"' scan
readable

if [ "$way" = lock ]; then
  IFS=$'\t' read -r name _ < "$work/catalogs.tsv"
  scanned=$judged/scans/$name/release
  jq -r '.findings[] | [.rule, .entry // "", .field // "", .detail // ""] | @tsv' "$scanned/scan.json" >&2
  [ -f "$scanned/confirm.json" ] || exit 1
  message=$(jq -r 'if .compiled then "" else .message end' "$scanned/confirm.json")
  [ -z "$message" ] || { echo "$message" >&2; exit 1; }
  "$programs/rigor-scan" catalog_lock --scan "$scanned/scan.json" --out "$work/lock" || stop "the lock of $name cannot be written"
  cat "$work/lock"
  exit 0
fi

# own.tsv: the findings of this tool. A catalog reaches the lists that its value names in its source, a list the entries of its source and of the
# catalog's units, and an entry the fields of its source
awk -F'\t' '
  function reach(catalog, list,    names, count, at, unit) {
    count = split(value["list", source[catalog], list], names, " ")
    for (at = 1; at <= count; at++) {
      if (used("entry", source[catalog], names[at])) continue
      for (unit in units) if (index(unit, catalog SUBSEP) == 1 && !still["entry", substr(unit, length(catalog) + 2), names[at]]) used("entry", substr(unit, length(catalog) + 2), names[at])
    }
  }
  function used(kind, path, name,    names, count, at) {
    if (!((kind, path, name) in value)) return 0
    if ((kind, path, name) in reached) return 1
    reached[kind, path, name] = 1
    if (kind == "entry") { count = split(value[kind, path, name], names, " "); for (at = 1; at <= count; at++) used("fields", path, names[at]) }
    return 1
  }
  function finding(rule, catalogs, path, line, text) { gsub(/["\\\t]/, " ", text); printf "%s\t%s\t{\"line\":%d,\"path\":\"%s\",\"text\":\"%s\"}\n", rule, catalogs, line, path, substr(text, 1, 160) }
  FILENAME ~ /catalogs\.tsv$/ { source[$1] = $3; listed[$3] = 1; next }
  FILENAME ~ /units\.of$/ { units[$1, $2] = 1; next }
  $1 == "odd" { finding("catalog-spelling", "", $2, $3, $4); next }
  $1 == "catalog" && !($2 in listed) { source[$2] = $2 }
  { value[$1, $2, $4] = $6; still[$1, $2, $4] = $5 == "static"; row[++rows] = $0 }
  END {
    for (at = 1; at <= rows; at++) {
      split(row[at], part, "\t")
      if (part[1] == "catalog") for (catalog in source) if (source[catalog] == part[2]) {
        count = split(part[6], names, " ")
        for (to = 1; to <= count; to++) if (("list", part[2], names[to]) in value) { reached["list", part[2], names[to]] = 1; reach(catalog, names[to]) }
      }
    }
    for (at = 1; at <= rows; at++) {
      split(row[at], part, "\t")
      if (part[1] ~ /^(entry|fields)$/ && !((part[1], part[2], part[4]) in reached)) finding("definition-unlisted", "", part[2], part[3], part[1] " " part[4])
    }
  }' "$work/catalogs.tsv" "$work/units.of" "$work/definitions.tsv" > "$work/own.tsv" || stop "the definitions cannot be compared with the catalogs"

# structure: the catalogs that the text defines, for `catalog-unlisted`
jq -R -n -c '[inputs | split("\t") | select(.[0] == "catalog")] | group_by(.[1]) | to_entries[] | .key as $number | .value | .[0][1] as $source |
  {schema: 1, label: "//\($source | sub("/[^/]*$"; "")):source_\($number)", kind: "c_library", deps: [], srcs: [$source], units: [{src: $source, functions: [], refs: [],
    files: [{path: $source, lines: (.[0][2] | tonumber), bytes: 1, longest_line: 1}],
    catalogs: [.[] | {file: $source, line: (.[2] | tonumber), object: .[3]}]}]}' "$work/definitions.tsv" |
  awk -v place="$judged/structure" '{ print > (place "/" NR ".json"); close(place "/" NR ".json") }'

awk -F'\t' '{ directory = $2; sub(/\/[^\/]*$/, "", directory)
  printf "[[catalog]]\nname = \"%s\"\nsource = \"%s\"\ntarget = \"//%s:catalog\"\nlock = \"%s\"\n\n", $1, $3, directory, $2 }' "$work/catalogs.tsv" > "$judged/catalogs.toml"
if [ -n "$names" ]; then cat "$names" >> "$judged/catalogs.toml"; fi
none=0000000000000000000000000000000000000000
printf '{"base": null, "changed": [], "frozen": null, "head": "%s", "merge_base": "%s", "tree": [], "version": 1}\n' $none "$base" > "$judged/gitfacts/gitfacts.json"
git -c core.quotePath=false ls-tree -r --name-only "$base" | { grep '\.lock$' || true; } | kept > "$work/base_files"
while IFS= read -r lock; do
  git cat-file blob "$base:$lock" > "$work/base_lock" || stop "$base:$lock cannot be read"
  if head -c 7 "$work/base_lock" | grep -q '^lock 1 '; then
    jq -R -s -c --arg path "$lock" '{name: (split("\n")[0] | split(" ")[2]), path: $path, text: .}' "$work/base_lock"
  fi
done < "$work/base_files" | jq -s -c '{schema: 2, locks: .}' > "$judged/base_locks.json"
ln -sfn "$root" "$judged/tree"
echo '{"gate": "catalog", "inputs": {"catalogs": "catalogs.toml", "scans": "scans", "tree": "tree", "gitfacts": "gitfacts", "base_locks": "base_locks.json",
  "approvals": null, "plan": null, "structure": "structure"}, "schema": 1}' > "$judged/manifest.json"
code=0
"$programs/rigor" judge catalog --inputs "$judged/manifest.json" --root "$judged" --out "$judged/out.json" > "$work/said" 2>&1 || code=$?
[ "$code" -le 1 ] || stop "the judge stopped: $(tail -n 1 "$work/said")"
cat "$work/own.tsv"
jq -r '[.findings[] | select(.severity == "error")] | group_by(del(.catalog))[] | [.[].catalog // empty] as $catalogs | .[0] |
  [.rule, ($catalogs[:3] | join(" ")) + (if ($catalogs | length) > 3 then " and \(($catalogs | length) - 3) more" else "" end), (del(.rule, .catalog, .severity) | tostring)] | @tsv' "$judged/out.json"
echo "catalogs: $(wc -l < "$work/catalogs.tsv") catalogs with $(jq -s '[.[].length] | add // 0' "$judged"/scans/*/release/scan.json) entries, $(jq '.locks | length' "$judged/base_locks.json") locks of the base, $(($(jq '[.findings[] | select(.severity == "error")] | length' "$judged/out.json") + $(wc -l < "$work/own.tsv"))) findings"
if [ -s "$work/own.tsv" ]; then code=1; fi
exit "$code"
