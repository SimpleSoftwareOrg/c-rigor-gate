#!/bin/bash
# tools/testtime.sh [--base REV] [ROOT]: no test in js, py or sh reads a real clock or waits for a fixed time (#278, docs/testtime.md).
# The words stand in tools/testtime.tsv, the exceptions of a repository in its tools/testtime/allowed.tsv (FILE, RULE, COUNT, REASON).
# With --base the list may only shrink against that commit. Exit: 0 clean, 1 findings, 2 cannot judge.
set -euo pipefail
export LC_ALL=C
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
list=tools/testtime/allowed.tsv
refuse() { echo "testtime: error: $1" >&2; exit 2; }
base=""
if [ "${1:-}" = --base ]; then [ -n "${2:-}" ] || refuse "--base needs a commit"; base="$2"; shift 2; fi
[ $# -le 1 ] || refuse "one folder, and --base before it"
cd -- "${1:-.}" || refuse "no folder ${1:-.}"
work="$(mktemp -d)"
trap 'rm -rf -- "$work"' EXIT

# a finding for each line of the list that is new or larger than at the base; a base without the list is the first one
list_grows() {
  git cat-file -e "$base^{commit}" 2> /dev/null || refuse "no commit $base"
  git cat-file -e "$base:./$list" 2> /dev/null || { echo "testtime: no list at $base, this is the first one"; return 0; }
  git show "$base:./$list" > "$work/base" || refuse "cannot read the list at $base"
  awk -F'\t' -v list="$list" '/^#/ || NF < 3 { next } part == 1 { old[$1 FS $2] = $3; next }
    $3 + 0 > old[$1 FS $2] + 0 { print list ":" FNR ": testtime-list: " $1 " may not get more than " old[$1 FS $2] + 0 " " $2 "."; bad = 1 }
    END { exit bad }' part=1 "$work/base" part=2 "$work/list"
}

language() { # of a file, by its ending or its first line; nothing for the others
  case "${1##*/}" in
    *.js | *.mjs | *.cjs | *.jsx) echo js ;;
    *.py) echo py ;;
    *.sh | *.bash) echo sh ;;
    *.*) ;;
    *) case "$(head -c 80 -- "$1" | tr -d '\0' | head -n 1)" in '#!'*python*) echo py ;; '#!'*node*) echo js ;; '#!'*sh*) echo sh ;; esac ;;
  esac
}

git ls-files -z --cached --others --exclude-standard > "$work/all" || refuse "git cannot list the files"
[ -s "$work/all" ] || refuse "no files"
[ "$(tr -cd '\t\n' < "$work/all" | wc -c)" = 0 ] || refuse "a file name holds a tab or a line end"
tr '\0' '\n' < "$work/all" | { grep -E '(^|/)(tests?|selftest)/|(^|/)test_[^/]*[.][^/.]*$|[^/]*(_test|-test|[.]test|[.]spec)[.][^/]*$' || true; } > "$work/tests"
while IFS= read -r file; do
  [ -f "$file" ] || continue # deleted here, a submodule, or a link to a folder
  [ -r "$file" ] || refuse "cannot read $file"
  lang="$(language "$file")"
  [ -z "$lang" ] || printf '%s\t./%s\n' "$lang" "$file"
done < "$work/tests" > "$work/files"
if [ -e "$list" ] || [ -L "$list" ]; then sed 's/\r$//' "$list" > "$work/list" || refuse "cannot read $list"; else : > "$work/list"; fi
sed 's|^[^#]|./&|' "$work/list" > "$work/rows"

grown=0
[ -z "$base" ] || list_grows || grown=1
code=0
awk -f "$here/testtime.awk" words=1 "$here/testtime.tsv" words=2 "$work/rows" words=3 "$work/files" > "$work/out" || code=$?
sed 's|^\./||' "$work/out"
[ "$code" != 2 ] || exit 2 # the judge has said why
case "$(tail -n 1 "$work/out")" in "testtime: "*" findings") ;; *) refuse "the judge did not finish" ;; esac
[ "$code" -le 1 ] || exit 2
[ "$grown" = 0 ] || code=1
exit "$code"
