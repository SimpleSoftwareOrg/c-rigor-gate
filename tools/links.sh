#!/bin/bash
# tools/links.sh [ROOT]: the build files of a product name what each target uses, and nothing else (docs/links.md). It needs no build: one question to
# Buck2, the #include lines, and for what no include explains the names in the sources. Four rules:
#   unused-dep       no file of the target includes a header of the dependency, and neither it nor what it links names a function of it
#   needless-export  a library offers a dependency on (exported_deps) that none of its public headers includes
#   missing-export   a public header includes a header that the library does not offer on
#   missing-dep      a file of the target includes a header that none of its dependencies hands on
# Environment: BUCK2 (default: the buck2 beside this file), LINKS_CONFIG (a --config-file for it), LINKS_TARGETS (the answer of Buck2 as a file, for a
# test). Exit: 0 clean, 1 findings, 2 cannot judge.
set -Eeuo pipefail
export LC_ALL=C
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
refuse() { echo "links: error: $1" >&2; exit 2; }
trap 'refuse "line $LINENO did not finish"' ERR # a step that ends with 1 is no finding
[ $# -le 1 ] || refuse "one folder"
cd -- "${1:-.}" || refuse "no folder ${1:-.}"
work="$(mktemp -d)"
trap 'rm -rf -- "$work"' EXIT

if [ -n "${LINKS_TARGETS:-}" ]; then
  cp -- "$LINKS_TARGETS" "$work/answer" || refuse "cannot read $LINKS_TARGETS"
else
  GIT_DIR=/nonexistent-for-buck2-identity "${BUCK2:-$here/buck2}" uquery ${LINKS_CONFIG:+--config-file "$LINKS_CONFIG"} --json \
    --output-attribute '^(buck.type|srcs|headers|exported_headers|deps|exported_deps)$' 'kind("^(cxx_library|cxx_binary|cxx_test)$", //...)' \
    > "$work/answer" 2> "$work/said" || { tail -n 20 "$work/said" >&2; refuse "Buck2 cannot name the targets"; }
fi
# One line for each fact: target, what it is, value. A name without a cell is one of the product; a select() or flags beside a source are walked through.
jq -r 'if length == 0 then error("no target") else . end | (keys[0] | sub("//.*"; "")) as $cell
  | def own: if startswith($cell + "//") then .[($cell | length):] else . end;
    def words: .. | strings | own | select(startswith("//"));
  to_entries[] | select(.key | test("//[.]|/plants(/|:)|//[^:]*:.*__facts_unit") | not) | (.key | own | sub("__bin$"; "")) as $target | .value
  | "\($target)\ttype\(.["buck.type"] | "\t" + .)",
    (.srcs | words | "\($target)\tsource\t\(.[2:])"), (.headers | words | "\($target)\tprivate\t\(.[2:])"),
    (.exported_headers | words | "\($target)\theader\t\(.[2:])"),
    (.exported_headers | objects | to_entries[] | select(.value | strings | test(":")) |
      "\($target)\tbuilt\t\($target[2:] | sub(":.*"; "/") | ltrimstr("/"))\(.key)"),
    (.deps | words | "\($target)\tdeps\t\(.)"), (.exported_deps | words | "\($target)\texported_deps\t\(.)")' \
  "$work/answer" > "$work/targets" 2> "$work/said" || { tail -n 5 "$work/said" >&2; refuse "the answer of Buck2 cannot be read"; }

here() { # here LIST: the files of LIST that are here; one that is here and cannot be read, or that a closed folder hides, ends the run
  local file folder
  while IFS= read -r file; do
    if [ -f "$file" ]; then
      [ -r "$file" ] || refuse "cannot read $file"
      printf '%s\n' "$file"
    else
      folder="./$file"
      while folder="${folder%/*}"; [ "$folder" != . ] && [ ! -d "$folder" ]; do :; done
      { [ -r "$folder" ] && [ -x "$folder" ]; } || refuse "cannot read ${folder#./}"
    fi
  done < "$1"
}
over() { # over LIST PROGRAM: the awk program over each file of LIST
  tr '\n' '\0' < "$1" | xargs -0 -r awk -f "$here/links_text.awk" -f "$here/$2"
}
awk -F'\t' '$2 ~ /^(source|private|header)$/ && !seen[$3]++ { print $3 }' "$work/targets" > "$work/named"
here "$work/named" > "$work/files" # a build writes the others
[ -s "$work/files" ] || refuse "no source of any target is here"
over "$work/files" links_includes.awk > "$work/includes"
# A header that no target names, and that is here: what it includes counts for who includes it.
cp -- "$work/includes" "$work/new"
while [ -s "$work/new" ]; do
  awk -F'\t' 'function plain(path) { while (sub(/\/\/+/, "/", path) || sub(/^[.]\//, "", path) || sub(/\/[.]\//, "/", path) ||
      sub(/[^\/.][^\/]*\/[.][.]\//, "", path)); return path }
    { folder = $1; sub(/[^\/]*$/, "", folder); if (sub(/^</, "", $2)) folder = ""; print plain($2); print plain(folder $2) }' "$work/new" | sort -u |
    awk 'FNR == NR { known[$0] = 1; next } !($0 in known) && !/^\//' "$work/files" - > "$work/maybe"
  here "$work/maybe" > "$work/more"
  over "$work/more" links_includes.awk > "$work/new"
  cat -- "$work/more" >> "$work/files"; cat -- "$work/new" >> "$work/includes"
done
sed -E -n 's|^//([^:]*):.*|\1|p' "$work/targets" | sort -u > "$work/packages"
while IFS= read -r package; do
  for name in BUCK.v2 BUCK; do [ ! -f "./$package/$name" ] || break; done
  [ -r "./$package/$name" ] || refuse "no build file in ${package:-.}"
  printf '%s\n' "./$package/$name"
done < "$work/packages" > "$work/builds"
over "$work/builds" links_written.awk > "$work/written"

judge() {
  awk -F'\t' -v asks="${asks:-0}" -f "$here/links.awk" part=files "$work/files" part=targets "$work/targets" part=includes "$work/includes" \
    part=written "$work/written" "$@"
}
read_of() { # read_of TARGETS: the files that are here of each target of the list
  awk -F'\t' 'FNR == NR { asked[$1] = 1; next } ($1 in asked) && $2 ~ /^(source|private|header)$/ { print $3 }' "$1" "$work/targets" | sort -u |
    awk 'FNR == NR { here[$0] = 1; next } $0 in here' "$work/files" -
}
# What no include explains may be used by its name alone: ask the sources of these pairs, and only these.
: > "$work/by_name"
asks=1 judge > "$work/asked" || refuse "the judge did not finish"
if [ -s "$work/asked" ]; then
  tr '\t' '\n' < "$work/asked" > "$work/sides"; read_of "$work/sides" > "$work/read"
  over "$work/read" links_names.awk > "$work/names"
  awk -F'\t' -f "$here/links_used.awk" part=asked "$work/asked" part=targets "$work/targets" part=names "$work/names" > "$work/answers"
  sed -n 's/^used\t//p' "$work/answers" > "$work/by_name"
  # A program may link a dependency for another part of it that names a function and not its module.
  sed -n 's/^part\t//p' "$work/answers" > "$work/parts"; sed -n 's/^wants\t//p' "$work/answers" > "$work/wants"
  if [ -s "$work/wants" ]; then
    read_of "$work/parts" > "$work/read"; over "$work/read" links_names.awk > "$work/names"
    awk -F'\t' -v linked=1 -f "$here/links_used.awk" part=asked "$work/wants" part=targets "$work/targets" part=names "$work/names" >> "$work/by_name"
  fi
fi
judge part=used "$work/by_name" > "$work/found" || refuse "the judge did not finish"
last="$(tail -n 1 "$work/found")"
sed '$d' "$work/found" | sort
case "$last" in
  "links: "*" targets, 0 findings") echo "$last" ;;
  "links: "*" targets, "*" findings") echo "$last"; exit 1 ;;
  *) refuse "the judge did not finish" ;;
esac
