#!/bin/bash
# tools/buildfiles.sh [ROOT]: the build files of a product call only the macros of the gate, and no other file tells Buck2 how to build
# (docs/buildfiles.md). It asks git for the files and needs no build. Rules: bad-call, bad-load, bad-statement, forbidden-file, unread, stale-row.
# Environment: BUILDFILES_ALLOW, the product's own list: kind (call, load, file, folder), name, place, reason, a tab between them.
# Exit: 0 clean, 1 findings, 2 cannot judge.
set -Eeuo pipefail
export LC_ALL=C
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
refuse() { echo "buildfiles: error: $1" >&2; exit 2; }
trap 'refuse "line $LINENO did not finish"' ERR
[ $# -le 1 ] || refuse "one folder"
work="$(mktemp -d)"
trap 'rm -rf -- "$work"' EXIT
: > "$work/allow"
[ -z "${BUILDFILES_ALLOW:-}" ] || cp -- "$BUILDFILES_ALLOW" "$work/allow" || refuse "cannot read $BUILDFILES_ALLOW"
echo "# the end" >> "$work/allow"
cd -- "${1:-.}" || refuse "no folder ${1:-.}"
macros="$(sed -n 's/^def \([a-z][a-z_0-9]*\)(.*/\1/p' "$here/../rules/c.bzl" | tr '\n' ' ')"
[ -n "$macros" ] || refuse "no macros in rules/c.bzl"

git -c core.quotePath=false ls-files -s > "$work/index" || refuse "git cannot name the files"
# Git puts a name with a tab, a new line, a quote or a backslash in quotes; the lists below cannot hold it.
if grep -F "$(printf '\t"')" "$work/index" > "$work/odd"; then refuse "a name that this check cannot hold: $(head -n 1 "$work/odd" | cut -f 2-)"; fi
awk -F '\t' '$1 !~ /^160000 / { print $2 }' "$work/index" > "$work/files"
# What a submodule or a linked folder holds, git does not name here. The gate's own submodule is no part of the product.
awk -F '\t' '$1 ~ /^160000 / && $2 != "gate" { print $2 }' "$work/index" > "$work/elsewhere"
awk -F '\t' '$1 ~ /^120000 / { print $2 }' "$work/index" > "$work/links"
while IFS= read -r file; do
  if [ -d "$file" ]; then printf '%s\n' "$file" >> "$work/elsewhere"; fi
done < "$work/links"
sed 's/$/\//' "$work/elsewhere" >> "$work/files"
if grep -nE '(^|/)BUCK[^/]*$|\.bzl$' "$work/files" | grep -vE '^[0-9]+:[A-Za-z0-9_./+@-]+$' > "$work/odd"; then
  refuse "a name that this check cannot hold: $(head -n 1 "$work/odd")"
fi
awk -F '\t' -v out="$work" '
  NR == FNR { if ($0 !~ /^#/ && ($1 == "file" || $1 == "folder")) { row[++rows] = $1; name[rows] = $2 } next }
  { for (i = 1; i <= rows; i++) if (row[i] == "folder" && index($0, name[i] "/") == 1) { used[i] = 1; next } }
  /\/$/ { print "finding\t" $0 ": forbidden-file: a submodule or a linked folder, whose files this check does not see"; next }
  /(^|\/)BUCK$/ { print > (out "/build"); next }
  /(^|\/)(BUCK[.]v2|TARGETS|TARGETS[.]v2|PACKAGE|BUCK_TREE|[.]buckconfig[^\/]*|[.]buckroot)$|[.](bzl|bxl|buckconfig)$|(^|\/)[.]buckconfig[.]d\// {
    for (i = 1; i <= rows; i++) if (row[i] == "file" && name[i] == $0) { used[i] = 1; next }
    print "finding\t" $0 ": forbidden-file: it tells Buck2 how to build" }
  END { for (i = 1; i <= rows; i++) if (used[i]) print "used\t" row[i] "\t" name[i] }' "$work/allow" "$work/files" > "$work/said"
[ -s "$work/build" ] || refuse "no build file"
while IFS= read -r file; do
  if [ ! -f "$file" ] || [ ! -r "$file" ]; then refuse "cannot read $file"; fi
done < "$work/build"
xargs -d '\n' -n 400 awk -v macros="$macros" -f "$here/buildfiles.awk" "$work/allow" < "$work/build" >> "$work/said"
if grep -q '^broken' "$work/said"; then
  refuse "the list, line $(sed -n 's/^broken\t//p;' "$work/said" | head -n 1): kind, name, place and reason, a tab between them"
fi
awk -F '\t' '
  FILENAME ~ /said$/ { if ($1 == "used") used[$2 "\t" $3 "\t" $4] = 1; else if ($1 == "finding") { print $2; found++ } next }
  FILENAME ~ /allow$/ { if ($0 == "" || $0 ~ /^#/) next
    if (!(($1 "\t" $2 "\t" ($1 ~ /^f/ ? "" : $3)) in used)) { print "the list: stale-row: " $1 " " $2 " " $3 ": nothing needs it"; found++ } next }
  { files++ }
  END { printf "buildfiles: %d build files, %d findings\n", files, found; exit found > 0 ? 3 : 0 }' "$work/said" "$work/allow" "$work/build" ||
  { [ $? = 3 ] && exit 1; refuse "the findings cannot be counted"; }
