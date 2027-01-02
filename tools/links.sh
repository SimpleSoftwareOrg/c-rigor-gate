#!/bin/bash
# tools/links.sh [ROOT]: the build files of a product name what each target uses, and nothing else (docs/links.md). It needs no build: one question to
# Buck2, the #include lines, and for what no include explains the names in the sources. Three rules:
#   unused-dep       no file of the target includes a header of the dependency or names a function of it
#   needless-export  a library offers a dependency on (exported_deps) that none of its public headers includes
#   missing-export   a public header includes a header that the library does not offer on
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
# One line for each fact: target, what it is, value. A name without a cell is one of the product.
jq -r 'if length == 0 then error("no target") else . end | (keys[0] | sub("//.*"; "")) as $cell
  | def own: if startswith($cell + "//") then .[($cell | length):] else . end;
    def file: own | select(startswith("//")) | .[2:];
    def words: if type == "array" then .[] else empty end | strings;
  to_entries[] | select(.key | test("//[.]|/plants(/|:)|//[^:]*:.*__facts_unit") | not) | (.key | own | sub("__bin$"; "")) as $target | .value
  | "\($target)\ttype\(.["buck.type"] | "\t" + .)",
    (.srcs | words | file | "\($target)\tsource\t\(.)"), (.headers | words | file | "\($target)\tprivate\t\(.)"),
    (.exported_headers | words | file | "\($target)\theader\t\(.)"),
    (.deps | words | own | select(startswith("//")) | "\($target)\tdeps\t\(.)"),
    (.exported_deps | words | own | select(startswith("//")) | "\($target)\texported_deps\t\(.)")' "$work/answer" > "$work/targets" 2> "$work/said" ||
  { tail -n 5 "$work/said" >&2; refuse "the answer of Buck2 cannot be read"; }

awk -F'\t' '$2 ~ /^(source|private|header)$/ && !seen[$3]++ { print $3 }' "$work/targets" > "$work/named"
tr '\n' '\0' < "$work/named" | { xargs -0 -r ls -d 2> /dev/null || true; } > "$work/files" # those that are here; a build writes the others
[ -s "$work/files" ] || refuse "no source of any target is here"
includes() { # includes LIST: each file of LIST and the name in each #include "..." line of it
  tr '\n' '\0' < "$1" | { xargs -0 -r grep -HE '^[[:space:]]*#[[:space:]]*include[[:space:]]*"[^"]+"' || true; } |
    sed -E 's/^([^:]+):[[:space:]]*#[[:space:]]*include[[:space:]]*"([^"]+)".*/\1\t\2/'
}
includes "$work/files" > "$work/includes"
# A header that no target names, and that is here: what it includes counts for who includes it.
cp -- "$work/includes" "$work/new"
while [ -s "$work/new" ]; do
  awk -F'\t' 'function plain(path) { while (sub(/^[.]\//, "", path) || sub(/\/[.]\//, "/", path) || sub(/[^\/.][^\/]*\/[.][.]\//, "", path)); return path }
    { folder = $1; sub(/[^\/]*$/, "", folder); print plain($2); print plain(folder $2) }' "$work/new" | sort -u |
    awk 'FNR == NR { known[$0] = 1; next } !($0 in known)' "$work/files" - | tr '\n' '\0' | { xargs -0 -r ls -d 2> /dev/null || true; } > "$work/more"
  includes "$work/more" > "$work/new"
  cat -- "$work/more" >> "$work/files"; cat -- "$work/new" >> "$work/includes"
done
sed -E -n 's|^//([^:]*):.*|./\1/BUCK|p' "$work/targets" | sort -u | tr '\n' '\0' | { xargs -0 -r ls -d 2> /dev/null || true; } |
  tr '\n' '\0' | xargs -0 awk -f "$here/links_written.awk" > "$work/written"

judge() {
  awk -F"\t" -v asks="${asks:-0}" -f "$here/links.awk" part=files "$work/files" part=targets "$work/targets" part=includes "$work/includes" \
    part=written "$work/written" "$@"
}
# What no include explains may be used by its name alone: ask the sources of these pairs, and only these.
: > "$work/by_name"
asks=1 judge > "$work/asked" || refuse "the judge did not finish"
if [ -s "$work/asked" ]; then
  awk -F'\t' 'FNR == NR { asked[$1] = asked[$2] = 1; next } ($1 in asked) && $2 ~ /^(source|private|header)$/ { print $3 }' "$work/asked" "$work/targets" |
    sort -u | awk 'FNR == NR { here[$0] = 1; next } $0 in here' "$work/files" - > "$work/read"
  tr '\n' '\0' < "$work/read" | xargs -0 awk -f "$here/links_names.awk" > "$work/names"
  awk -F'\t' -f "$here/links_used.awk" part=asked "$work/asked" part=targets "$work/targets" part=names "$work/names" > "$work/by_name"
fi
judge part=used "$work/by_name" > "$work/found" || refuse "the judge did not finish"
sed '$d' "$work/found" | sort
case "$(tail -n 1 "$work/found")" in
  "links: "*" targets, 0 findings") tail -n 1 "$work/found" ;;
  "links: "*" targets, "*" findings") tail -n 1 "$work/found"; exit 1 ;;
  *) refuse "the judge did not finish" ;;
esac
