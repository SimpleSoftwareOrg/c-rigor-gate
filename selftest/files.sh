#!/usr/bin/env bash
# What the files of the gate say of each other, without a build: no Python file, no call and no name of it; every file that a text names is
# there; and what is written down in two places (a rule and the C, a policy and a header, the gates and the documents) is the same in both.
# Reads the files that git tracks. Needs bash, git, jq and the GNU tools. selftest/files.txt has the exceptions, each with its reason.
set -uo pipefail
export LC_ALL=C

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$root" || exit 1
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT

step=0 failures=0
begin() { step=$((step + 1)); echo "[$step] $1"; CUR="$1"; }
fail() { echo "FAIL [$step]: $1" >&2; failures=$((failures + 1)); }
die() { fail "$1"; exit 1; }
tracked() { git ls-files -- "$@" > "$out/tracked" && [ -s "$out/tracked" ] || die "git names no file for $*"; } # to $out/tracked
none() { [ ! -s "$out/left" ] || { cut -c1-240 "$out/left" >&2; fail "$CUR"; }; }                                # $out/left is empty
same() { [ -s "$1" ] && [ -s "$2" ] || die "$CUR: there is nothing to compare"; diff -u "$1" "$2" >&2 || fail "$CUR"; }
scripts() { # scripts FILE...: those that are shell scripts: a .sh, tools/buck2-auto, or a first line that starts sh or bash
  awk 'FNR == 1 { if (FILENAME ~ /\.sh$/ || FILENAME == "tools/buck2-auto" || $0 ~ /^#!.*[\/ ](ba)?sh([ \t]|$)/) print FILENAME; nextfile }' "$@"
}
# unpulled FILE...: each line, joined over backslash continuations and without its comment, that names docker and later run or create
# but not --pull=never, as FILE:LINE:TEXT. It reads no shell: whatever comes before docker, the line counts
unpulled() {
  awk 'function uncomment(text,    at, char, quote, kept) {
      for (at = 1; at <= length(text); at++) {
        char = substr(text, at, 1)
        if (quote == "" && char == "#" && (at == 1 || substr(text, at - 1, 1) ~ /[ \t;|&(]/)) break
        if (char == "\\" && quote != sq) { kept = kept substr(text, at, 2); at++; continue }
        if (char == "\"" || char == sq) { if (quote == "") quote = char; else if (quote == char) quote = "" }
        kept = kept char
      }
      return kept
    }
    BEGIN { sq = sprintf("%c", 39); edge = "[^[:alnum:]_.-]" }
    FNR == 1 { held = "" }
    held == "" { first = FNR }
    /(^|[^\\])(\\\\)*\\$/ { held = held substr($0, 1, length($0) - 1) " "; next }
    { line = uncomment(held $0); held = "" }
    line ~ ("(^|" edge ")docker(" edge ".*)?" edge "(run|create)(" edge "|$)") && line !~ /--pull=never/ { print FILENAME ":" first ":" line }' "$@"
}
# numbers FILE NAME...: the NAME = NUMBER of a rule or of a C enum, as `NAME NUMBER`
numbers() {
  local file="$1" name; shift
  for name; do grep -oE "\\b$name = [0-9]+" "$file" | sed 's/ = / /' | sort -u; done
}
strings() { grep -oE '"[^"]+"' | tr -d '"'; }
# Records of decisions and of measurements, and what another tool wrote: they say what was.
records=(':!plan' ':!docs/design' ':!docs/problem-classes')

# excepted: the lines `FILE:LINE:TEXT` of the standard input that still have PATTERN when what files.txt accepts for FILE is taken out.
# An entry of files.txt is for one file, or for every file below it when it ends with a slash.
excepted() {
  PATTERN="$1" awk -F '\t' '
    NR == FNR { if ($0 !~ /^(#|$)/) { if (NF != 3 || $3 == "") { print "selftest/files.txt:" FNR ": FILE, TEXT and REASON, with tabs"; next } n++; file[n] = $1; text[n] = $2 }; next }
    { line = $0; name = $0; sub(/:.*/, "", name); sub(/^[^:]*:[^:]*:/, "", line)
      for (i = 1; i <= n; i++) if ((file[i] ~ /\/$/ ? index(name, file[i]) == 1 : name == file[i]) && gsub(text[i], "", line)) used[i] = 1
      if (tolower(line) ~ ENVIRON["PATTERN"]) print $0 }
    END { for (i = 1; i <= n; i++) if (used[i]) print file[i] "\t" text[i] >> "/dev/fd/3" }' selftest/files.txt - 3>> "$out/used"
}

# what calls or names Python or another interpreter, in lower case
words='python|\.py([^a-z0-9_]|$)|(^|[^a-z0-9_])(pypy[0-9.]*|uvx|conda|pytest|py_(binary|library|test)|(pip[0-9.]*|pipx|uv) +(add|download|install|lock|pip|run|sync|tool|venv|wheel))([^a-z0-9_]|$)'
words="$words|(^|[^a-z0-9_])(perl|ruby|node|lua|php)[0-9.]* +(-[a-z]|[^ ]+\\.(pl|rb|[cm]?js|lua|php)([^a-z0-9_]|\$))"
begin "no file is Python, calls it or names it, and none needs another interpreter"
tracked .
grep -iE '(^|/)[^/]*python[^/]*$|\.(py[a-z]?|ipynb|whl)$|(^|/)(requirements[^/]*\.txt|pyproject\.toml|pipfile[^/]*|(uv|poetry)\.lock|tox\.ini)$' "$out/tracked" >&2 && fail "Python files"
git grep -nIiE "$words" -- . "${records[@]}" ':!selftest/files.sh' ':!selftest/files.txt' > "$out/python"
[ "$?" -le 1 ] || die "git grep"
excepted "$words" < "$out/python" > "$out/left"
none
{ git ls-files -s | awk '$1 == "100755" { print substr($0, index($0, "\t") + 1) }'; git grep -nI '^#!' -- . | sed -n 's/:1:#!.*//p'; } | sort -u > "$out/programs"
[ -s "$out/programs" ] || die "no file is a program"
while IFS= read -r file; do
  IFS= read -r line < "$file"
  case "$line" in "#!/bin/sh" | "#!/bin/bash" | "#!/bin/bash -p" | "#!/usr/bin/env bash") ;; *) left="$(printf "%s:1:%s\n" "$file" "$line" | excepted .)" || fail "selftest/files.txt cannot be read"; [ -z "$left" ] || fail "$file is a program of $line" ;; esac
done < "$out/programs"

begin "every file that a text names is there"
tracked '*.md' rules toolchains tools gate .github ctest rt sim policy native third_party 'selftest/*.sh' selftest/canary selftest/sim/data '.buckconfig*' "${records[@]}" \
  ':!native/tests/cases/*/*.cases' ':!native/tests/oracle/judges' # the worlds of recorded cases name their own files
ours='(canaries|ctest|docs|examples|gate|native|plan|policy|products|rt|rules|selftest|sim|third_party|toolchains|tools|tripwires|\.github)/[A-Za-z0-9_./-]*[A-Za-z0-9_]\.(sh|bzl|bxl|c|h|md|toml|json|jq|txt|yml|patch)\b'
whole='(gate|native|selftest|tools)/[A-Za-z0-9_./-]*[A-Za-z0-9_](?![A-Za-z0-9_*])' # these also without an extension: a program or a directory
# One grep reads all files (-s): with two, the one that finds nothing would look like a failure.
xargs -s 1000000 -d '\n' grep -noP "(?<![A-Za-z0-9_./-])(gate//)?($whole|$ours)" -- < "$out/tracked" > "$out/named" || die "no text names a file"
tracked canaries tripwires examples # their products have directories of the same names, but not these files
xargs -s 1000000 -d '\n' grep -noP '(?<![A-Za-z0-9_./-])((native|rules|selftest|toolchains)/[A-Za-z0-9_./-]*[A-Za-z0-9_]|docs/[a-z-]+\.md\b)' -- < "$out/tracked" >> "$out/named" || die "no canary names a file"
git ls-files | awk -F / '{ path = $1; print path; for (i = 2; i <= NF; i++) print path = path "/" $i }' | sort -u > "$out/there" # with the directories
awk 'NR == FNR { there[$0]; next } { name = $0; sub(/^[^:]*:[^:]*:(gate\/\/)?/, "", name); inside = name; sub(/^gate\//, "", inside) } # a product has the gate in gate/
  !(name in there) && !(inside in there)' "$out/there" "$out/named" | excepted . > "$out/left"
git ls-files selftest/canary | while IFS= read -r script; do # a script of the pack calls the files beside it
  grep -oP '"\$here/\K[A-Za-z0-9_][A-Za-z0-9_.-]*' "$script" | sort -u | while IFS= read -r name; do
    grep -qxF "selftest/canary/$name" "$out/there" || echo "$script: \$here/$name"
  done
done >> "$out/left"
none

begin "every link of a document leads to a file, and every section that a text names is there"
tracked '*.md' "${records[@]}"
while IFS= read -r file; do
  grep -oE '\]\([^) ]+' "$file" | cut -c3- | grep -vE '^[a-z]+:' | while IFS='#' read -r link section; do
    link="${link:+$(dirname "$file")/$link}"
    [ -e "${link:-$file}" ] || { echo "$file: $link"; continue; }
    [ -z "$section" ] || sed -n 's/^##* //p' "${link:-$file}" | tr '[:upper:] ' '[:lower:]-' | tr -cd 'a-z0-9_\n-' | grep -xF -- "$section" > /dev/null || echo "$file: $link#$section"
  done
done < "$out/tracked" > "$out/left"
tracked . "${records[@]}" ':!selftest/files.sh'
xargs -s 1000000 -d '\n' grep -noP '[a-z-]+\.md[])`]*(\([^)]*\))?,? \(?"[^"]+"' -- < "$out/tracked" > "$out/sections" || die "no text names a section"
while IFS=: read -r file line text; do
  name="docs/${text%%.md*}.md" title="${text#*\"}"
  [ ! -f "$name" ] || grep -E '^(#|- |\*|\|)' "$name" | grep -iF -- "${title%\"}" > /dev/null || echo "$file:$line:$text"
done < "$out/sections" >> "$out/left"
none

begin "each table of the documents that many changes add rows to is sorted by its first column, or is excepted with its reason (#728)"
# unsorted EXCEPTIONS DOCUMENT...: each row of a table of a DOCUMENT that comes before the row above it in the order of the first column without its ` and * marks
# (the header row and the |---| row stay first; a table in a ``` block is text), each exception of a sorted table and each exception that names no table. An exception
# of a table is an entry of EXCEPTIONS with the DOCUMENT as its FILE and a regular expression of the table's header row that starts with `^\|` as its
# TEXT: two tables with one header row are excepted together. The exceptions that hold go to the descriptor 3, as FILE<tab>TEXT.
unsorted() {
  awk -F '\t' '
    function first(row) { sub(/^\| */, "", row); sub(/ *\|.*$/, "", row); gsub(/[`*]/, "", row); return row }
    function finish(   i, held) {
      if (!start) return
      for (i = 1; i <= n; i++) if (file[i] == document && head ~ text[i]) {
        named[i] = held = 1
        if (bads) print file[i] "\t" text[i] >> "/dev/fd/3"; else print document ":" start ": the exception " text[i] " is for a sorted table: " head
      }
      if (!held) for (i = 1; i <= bads; i++) print bad[i]
      start = bads = 0
    }
    FILENAME == ARGV[1] { if ($0 !~ /^#/ && substr($2, 1, 3) == "^\\|") { n++; file[n] = $1; text[n] = $2 }; next }
    FNR == 1 { finish(); fence = 0 }
    /^```/ { fence = !fence }
    { row = !fence && /^\|/ }
    row && !start { start = FNR; head = $0; count = 0; document = FILENAME }
    row && ++count > 2 { key = first($0); if (count > 3 && key < last) bad[++bads] = document ":" FNR ": the table of line " start " is not sorted by its first column: " key " after " last; last = key }
    !row { finish() }
    END { finish(); for (i = 1; i <= n; i++) if (!named[i]) print ARGV[1] ": the exception " file[i] " " text[i] " names no table" }' "$@"
}
mkdir -p "$out/sorted"
cat > "$out/sorted/a.md" << 'END'
| ordered | v |
|---|---|
| b | 1 |
| a | 2 |

| out | v |
|---|---|
| a | 1 |
| c | 2 |
| b | 3 |
| d | 4 |
| a | 5 |
```
| fenced | v |
|---|---|
| b | 1 |
| a | 2 |
```
| plain | v |
|---|---|
| a | 1 |
| a | 2 |
| b | 3 |
| `x` | 4 |
| `x-y` (control) | 5 |
| **y** | 6 |
END
printf "$out/sorted/a.md\t%s\treason\n" '^\| ordered \|' '^\| plain \|' '^\| nowhere \|' > "$out/sorted/files.txt"
unsorted "$out/sorted/files.txt" "$out/sorted/a.md" 3> "$out/sorted/held" | sed "s#$out/sorted/##g" > "$out/sorted/found"
cat "$out/sorted/held" >> "$out/sorted/found"
printf '%s\n' 'a.md:10: the table of line 6 is not sorted by its first column: b after c' 'a.md:12: the table of line 6 is not sorted by its first column: a after d' \
  'a.md:19: the exception ^\| plain \| is for a sorted table: | plain | v |' 'files.txt: the exception a.md ^\| nowhere \| names no table' "$out/sorted/a.md	^\\| ordered \\|" > "$out/wanted"
same "$out/sorted/found" "$out/wanted"
unsorted selftest/files.txt docs/canaries.md docs/grade.md docs/structure.md 3>> "$out/used" > "$out/left"
none

begin "every exception is needed"
grep -vE '^(#|$)' selftest/files.txt | cut -f1,2 | sort > "$out/exceptions"
sort -u "$out/used" > "$out/needed"
same "$out/exceptions" "$out/needed"

begin "the fact scanner knows each library of the gate that a product can link"
{ sed -n 's/^    name = "\(.*\)",$/ctest:\1/p' ctest/BUCK; cat third_party/ALLOWED_LABELS third_party/ALLOWED_TEST_LABELS | sed 's#^gate//##'; echo rt:require; echo rt:conv; } | sort > "$out/libraries"
sed -n '/^static const char \*const gate_targets\[/,/^};/p' native/scan/labels.c | strings | sort > "$out/known"
same "$out/libraries" "$out/known"

begin "the system libraries of rules/c.bzl are those of the C"
grep '^_SYSTEM_LIBS = \[' rules/c.bzl | strings > "$out/rule"
grep '^const char \*const facts_system_libs\[\]' native/src/facts.c | strings > "$out/c"
same "$out/rule" "$out/c"

begin "native/tools/cc_build.sh builds with the flags of native/c.bzl, read from it, and refuses a form it does not read; native/ sets flags nowhere else (#559)"
{
  awk '$0 == "def _compile_flags():" { on = 1 } on && $0 == "" { exit } on' native/c.bzl
  for block in _COMPILE_BY_MODE _LINK_BY_MODE; do
    awk -v block="$block" '$0 == block " = {" { on = 1; next } on && $0 == "}" { exit } on' native/c.bzl | grep -oE '^    "[^"]+": \[' | sort
  done
} > "$out/rule"
printf '%s\n' 'def _compile_flags():' '    return select(_COMPILE_BY_MODE) + SEALED_HEAD' '    "DEFAULT": [' '    "toolchains//:san": [' \
  '    "DEFAULT": [' '    "toolchains//:san": [' > "$out/known"
same "$out/rule" "$out/known"
for mode in release san; do
  { sh native/tools/cc_build.sh flags "$mode" && sh native/tools/cc_build.sh link "$mode"; } | tr ' ' '\n' |
    grep -xE -e '-Werror|-Wframe-larger-than=512|-std=c17|-lm|-fsanitize=.*' | sort | tr '\n' ' '
  echo
done > "$out/flags"
printf '%s\n' '-Werror -Wframe-larger-than=512 -lm -std=c17 ' \
  '-Werror -Wframe-larger-than=512 -fsanitize=address,undefined,leak -fsanitize=address,undefined,leak -lm -std=c17 ' > "$out/known"
same "$out/flags" "$out/known"
mkdir -p "$out/drift/tools"
cp native/tools/cc_build.sh "$out/drift/tools/cc_build.sh"
for plant in 's/(\n    "-Wall",\n)/$1    # "-w",\n/' 's/(\n    "-Wimplicit-fallthrough",\n)\]\n/$1] + ["-Wundef"]\n/' 's/(\n    "-Wall",)\n/$1  # all\n/' \
  's/("DEFAULT": \["-O2")/$1, "-w"] + ["-w"/' 's/(\n_LINK_BY_MODE = \{\n)/$1    # "DEFAULT": ["-w"],\n/' 's/(\n_SAN = "[^"]*")\n/$1 + ",thread"\n/'; do
  perl -0pe "$plant" native/c.bzl > "$out/drift/c.bzl"
  if cmp -s native/c.bzl "$out/drift/c.bzl"; then
    echo "not planted: $plant"
  elif sh "$out/drift/tools/cc_build.sh" flags release > /dev/null 2>&1; then
    echo "read: $plant"
  else
    echo "refused (exit $?)"
  fi
done > "$out/drift/results"
printf 'refused (exit 2)\n%.0s' 1 2 3 4 5 6 > "$out/known"
same "$out/drift/results" "$out/known"
# flag_uses C_BZL: every flags attribute of the build files of native/ (its fixture products aside), C_BZL read as native/c.bzl
flag_uses() {
  git ls-files native | grep -E '(^|/)(BUCK|TARGETS)$|\.bzl$' | grep -v '^native/tests/oracle/' | grep -vxF native/c.bzl > "$out/build_files"
  { grep -E 'flags[[:space:]]*=|flags"' "$1" | sed 's|^|native/c.bzl: |'; xargs grep -HE 'flags[[:space:]]*=|flags"' < "$out/build_files"; } || true
}
flag_uses native/c.bzl > "$out/uses"
{ printf 'native/c.bzl:     %s\n' '"compiler_flags": attrs.list(attrs.arg(), default = []),' '"linker_flags": attrs.list(attrs.arg(), default = []),'
  printf 'native/c.bzl:         %s\n' 'compiler_flags = _compile_flags(),' 'compiler_flags = _compile_flags(),' 'linker_flags = select(_LINK_BY_MODE),'; } > "$out/known"
same "$out/uses" "$out/known"
for plant in 's/compiler_flags = _compile_flags\(\),/compiler_flags = _compile_flags() + ["-Wundef"],/' \
  's/linker_flags = select\(_LINK_BY_MODE\),/linker_flags = select(_LINK_BY_MODE) + ["-Wl,-z,defs"],/' \
  's/(        headers = headers,\n)/$1        preprocessor_flags = ["-DNDEBUG"],\n/' 's/(        headers = headers,\n)/$1        exported_linker_flags = ["-lpthread"],\n/'; do
  perl -0pe "$plant" native/c.bzl > "$out/drift/uses.bzl"
  if cmp -s native/c.bzl "$out/drift/uses.bzl"; then
    echo "not planted: $plant"
  elif flag_uses "$out/drift/uses.bzl" | cmp -s - "$out/known"; then
    echo "missed: $plant"
  else
    echo refused
  fi
done > "$out/drift/uses"
printf 'refused\n%.0s' 1 2 3 4 > "$out/known"
same "$out/drift/uses" "$out/known"

begin "native/tools/test.sh and test_only run a part only on its build, as OUT_DIR/mode says: a release build without the trace shims runs no part of a san build"
box="$out/modes"
mkdir -p "$box/native/tools" "$box/build"
cp native/tools/test_only "$box/native/tools/"
printf '%s\n' '#!/bin/sh' > "$box/native/tools/modules"
printf '%s\n' '#!/bin/sh' 'echo ran >> "$(dirname "$0")/ran"' 'echo use-after-poison' > "$box/build/arena_test"
chmod +x "$box/native/tools/modules" "$box/build/arena_test"
for mode in none 'release 0' 'san 0' 'release 2'; do
  rm -f "$box/build/ran" "$box/build/mode"
  [ "$mode" = none ] || echo "$mode" > "$box/build/mode"
  code=0
  sh "$box/native/tools/test_only" "$box/build" script:arena_poison script:trace_test script:grade_looks script:judge_looks > "$box/said" 2>&1 || code=$?
  echo "$mode: exit $code, arena_test $([ -e "$box/build/ran" ] && echo ran || echo 'not run'), $(grep -c 'skipped\|not run' "$box/said") skipped"
done > "$box/results"
rm -f "$box/build/mode"
code=0
sh native/tools/test.sh "$box/build" > /dev/null 2>&1 || code=$?
echo "test.sh without a mode: exit $code" >> "$box/results"
printf '%s\n' 'none: exit 2, arena_test not run, 0 skipped' 'release 0: exit 0, arena_test not run, 4 skipped' \
  'san 0: exit 0, arena_test ran, 3 skipped' 'release 2: exit 2, arena_test not run, 0 skipped' 'test.sh without a mode: exit 2' > "$out/known"
same "$box/results" "$out/known"

begin "the budgets of rules/fuzz.bzl are those of the C: the floor of a declared runs, those of the tiers, and the maximum"
numbers rules/fuzz.bzl FUZZ_FLOOR_RUNS FUZZ_MERGE_RUNS FUZZ_NIGHTLY_RUNS FUZZ_MAX_RUNS > "$out/rule"
numbers native/src/fuzz.h FUZZ_FLOOR_RUNS FUZZ_MERGE_RUNS FUZZ_NIGHTLY_RUNS FUZZ_MAX_RUNS > "$out/c"
same "$out/rule" "$out/c"

begin "each hang guard of rules/fuzz.bzl, with the time it leaves for the replay and the start, stays within the quiet limit of its tier"
{ numbers rules/fuzz.bzl FUZZ_MERGE_SECONDS FUZZ_NIGHTLY_SECONDS FUZZ_START_SECONDS; numbers native/grade/tree_limits.c MERGE_QUIET_SECONDS NIGHTLY_QUIET_SECONDS; } > "$out/guards"
awk '{ n[$1] = $2; seen++ } END {
  within = seen == 5 && n["FUZZ_START_SECONDS"] > 0 && n["FUZZ_MERGE_SECONDS"] > 0 && n["FUZZ_NIGHTLY_SECONDS"] > 0
  within = within && n["FUZZ_MERGE_SECONDS"] + n["FUZZ_START_SECONDS"] <= n["MERGE_QUIET_SECONDS"]
  exit !(within && n["FUZZ_NIGHTLY_SECONDS"] + n["FUZZ_START_SECONDS"] <= n["NIGHTLY_QUIET_SECONDS"]) }' "$out/guards" || fail "$CUR: $(tr '\n' ' ' < "$out/guards")"

begin "the rules read only the root cell's configuration, and only keys that a grade sets"
# glibc_only is the one that no grade sets: it can only refuse (rules/c.bzl), and in a grade the module's policy entry refuses a system library
# that it does not list (system-lib-not-allowed). fuzz_runs and fuzz_seconds are not set by a grade either: they only lower, the budget below the
# tier's stays in stats.json (fuzz-budget-declared), and the judge refuses one below the floor.
# fuzz_compare_hooks is not set by a grade: there the comparison hooks stay on, whatever the product's own .buckconfig says (docs/fuzz.md).
# dl_packages is not set by a grade: without it no package may declare `dl` (rules/c.bzl), so a grade refuses such a product until a grade carries the line.
# mutants_list is not set by a grade: tools/mutants.sh opens closed test kits with it for its one target, and who may see a target judges nothing.
# script_check.local is not set by a grade: it only leaves out the gate's own checks that need this machine, and a grade has none (native/check.bzl).
tracked '*.bzl' '*.bxl' '*BUCK'
xargs -d '\n' grep -hoE 'read_(root_)?config\([^)]*\)?' -- < "$out/tracked" | sort -u > "$out/reads"
cat > "$out/wanted" <<'END'
read_root_config("cells", "gate")
read_root_config("cells", native.get_cell_name()
read_root_config("rbe", "cache_only", "false")
read_root_config("rbe", "worker_image_digest", "")
read_root_config("rigor", "dl_packages", "")
read_root_config("rigor", "fuzz_compare_hooks", "on")
read_root_config("rigor", "fuzz_runs", None)
read_root_config("rigor", "fuzz_seconds", None)
read_root_config("rigor", "fuzz_tier", "merge")
read_root_config("rigor", "glibc_only", "false")
read_root_config("rigor", "grade_root", "")
read_root_config("rigor", "house_rules", "no")
read_root_config("rigor", "mutants_list", "")
read_root_config("rigor", "sim_salt", "")
read_root_config("rigor", "sim_soak_days", "0")
read_root_config("rigor", "tools")
read_root_config("script_check", "local", "true")
read_root_config("script_check", "scratch", "/tmp")
END
same "$out/wanted" "$out/reads"

begin "the gate pins the image of its workers, the one that tools/worker-image/files.txt lists"
# worker-image.yml builds the image again when something in tools/worker-image changes, and compares its Id with image.id and its files with files.txt
pin="$(bash selftest/tool.sh pin .buckconfig)" || fail "$CUR"
[ "$pin" = "$(tr -d '[:space:]' < tools/worker-image/image.id)" ] || fail "$CUR: .buckconfig pins $pin, and tools/worker-image/image.id is another image"

# python_in LIST: the lines of a list of an image's files (tools/worker-image/build.sh) whose path or link names Python: an interpreter, a
# library, a folder of it or of its packages, a source or compiled file of it, in any version, folder and case
python_in() { grep -iE 'python|pypy|\.py[a-z]?( -> |$)|(^| |/)(dist|site)-packages(/| |$)' "$1"; }
begin "the image of the workers has no Python: no interpreter, library, folder or file of it (#696)"
# So an action that calls Python fails, also where the call is built at run time and no text shows it
[ "$(wc -l < tools/worker-image/files.txt)" -gt 1000 ] && grep -qE ' usr/bin/bash$' tools/worker-image/files.txt || die "$CUR: tools/worker-image/files.txt is not the list of an image"
python_in tools/worker-image/files.txt > "$out/left"
none

begin "the check of the image finds each kind of name of Python, whatever its version and folder, and nothing else"
sed 's/^/-rwxr-xr-x 0\/0 9 0123 /' > "$out/image.red" <<'END'
usr/bin/python3.12
usr/bin/python3 -> python3.12
usr/local/bin/python
opt/tools/Python-2.7/bin/run
usr/bin/interpreter -> ../lib/python3.13/bin/main
usr/bin/pypy3
opt/micropython
usr/lib/x86_64-linux-gnu/libpython3.12.so.1.0
usr/lib/libpypy3.11-c.so
usr/lib/python3/
usr/lib/python3.12/os.pyc
srv/lib/dist-packages/
srv/site-packages/yaml/loader
usr/share/gdb/auto-load/printers.py
opt/app/module.pyc
opt/app/tool.pyz
usr/bin/tool -> /opt/app/tool.py
END
sed 's/^/-rwxr-xr-x 0\/0 9 0123 /' > "$out/image.green" <<'END'
usr/bin/perl5.38.2
usr/lib/apt/methods/copy
usr/share/doc/libc6/copyright
usr/share/doc/git/contrib/subtree/COPYING -> ../../../../common-licenses/GPL-2
usr/share/happy.pyramid
END
cat "$out/image.green" "$out/image.red" > "$out/image"
python_in "$out/image" > "$out/image.found"
same "$out/image.red" "$out/image.found"

begin "each fact scanner gets the first and the second run of every unit in its own action, the product's root and the reserved prefixes"
for rule in c_facts c_san_facts c_android_facts c_msan_facts c_tsan_facts; do
  grep -q "^$rule = rule(impl = _facts_impl, " rules/facts.bzl || fail "$rule is not a rule of _facts_impl"
done
# One action per target (#530, #340): each unit's compile command from the compilation database, its two runs written by the action that scans them,
# and the called-function sets read from those first runs. The prelude's `[preprocessed]` (a separate -E action per unit) is read by nothing.
for text in '"facts_batch",' 'batch.add("--unit", name, first_runs[name].as_output(), inert.as_output(), objects[name][DefaultInfo].default_outputs[0])' \
  'batch.add(cmd_args(hidden = command))' 'batch.add("--commands", ctx.actions.write_json("commands.json", unit_commands), "--", cmd)' \
  'ctx.actions.run(batch, category = "c_facts")' 'calls_cmd.add("--unit", name, first_runs[name])' \
  '"_reserved_prefixes": attrs.source(default = "gate//third_party:RESERVED_PREFIXES")' 'cmd.add("--reserved-prefixes", ctx.attrs._reserved_prefixes)' '"--product-root",'; do
  grep -qF -- "$text" rules/facts.bzl || fail "rules/facts.bzl has no $text"
done
grep -nF 'preprocessed"]' rules/facts.bzl && fail "rules/facts.bzl reads the prelude's preprocessed text"
for text in 'add_literal(work.arena, &words, "--first-run");' 'add_literal(work.arena, &words, "--out");' 'return facts_inert_main(work, (int)words.count, words.items);' \
  'if (code != TOOL_DONE) {' 'return cscan_main(batch->work, (int)words.count, words.items);'; do
  grep -qF -- "$text" native/scan/facts_batch.c || fail "native/scan/facts_batch.c has no $text"
done

begin "each kind of action in rules/ either runs only the gate's programs or may run the product, and the driver knows which (#533)"
# A Timeout of an action of the first list is the farm's failure (native/grade/event_log.c); of every other kind, the product's. These may run a compiler,
# a linker or the product, so the product can make them slow:
product_kinds='android_so_check apk_align apk_check apk_java apk_lab apk_link apk_pack apk_res apk_sign apk_strip c_facts caller_check caller_text catalog_compile catalog_unit
cov_report c_structure_unit ctest_results fuzz_run model_check model_run mutant_compile mutant_compile_header mutant_compile_header_o0 mutant_compile_o0 mutant_header_merge
mutant_perf mutant_run objection_run perf_run promise_compare promise_graded_text promise_preprocess promise_preprocess_test promise_proof promise_proved promise_scan promise_source_preprocess shared_compile shared_link sim_run sim_soak wasm_compile wasm_link'
# category_kinds: every kind that the `category =` lines and `"category":` keys of the standard input (FILE:LINE:TEXT) name, both branches of a conditional
# too. A value that is not one string, or strings chosen by `if ... else`, cannot be read here: it is printed as FILE:LINE: [VALUE]
category_kinds() {
  local file number text value
  while IFS=: read -r file number text; do
    value=$(sed -E 's/.*(\bcategory *= *|"category" *: *)//; s/^(("[^"]*"|[^",)}])*).*/\1/; s/ *$//' <<< "$text")
    if grep -qxE '"[a-z_0-9]+"( if [^"]+ else "[a-z_0-9]+")*' <<< "$value"; then strings <<< "$value"; else echo "$file:$number: [$value]"; fi
  done
}
category_kinds > "$out/kinds" << 'END'
t.bzl:1:    ctx.actions.run(cmd, category = "plain", identifier = name)
t.bzl:2:        category = "product_kind" if extra else "gate_only_else",
t.bzl:3:        category = kind,
t.bzl:4:        category = "a" + suffix,
t.bzl:5:        category =
t.bzl:6:    extra = {"category": "dict_kind", "identifier": name}
t.bzl:7:    extra = {"category": kind}
END
printf '%s\n' plain product_kind gate_only_else 't.bzl:3: [kind]' 't.bzl:4: ["a" + suffix]' 't.bzl:5: []' dict_kind 't.bzl:7: [kind]' > "$out/wanted"
same "$out/kinds" "$out/wanted"
# spreads FILE...: each line of Starlark with a `**` or a `getattr` in its code, as FILE<tab>TEXT<tab>LINE, where TEXT is the code of the line without its
# comment and its edges, and each string, of one line or of three quotes over many, is "" on the line where it ends. Arguments taken from a dict, or an
# attribute taken by name, could hand an action a category that the reading above never sees.
spreads() {
  awk '
    FNR == 1 { quote = "" }
    { text = $0; kept = ""; at = 1
      while (at <= length(text)) {
        char = substr(text, at, 1)
        if (quote != "") {
          if (char == "\\") at += 2
          else if (substr(text, at, length(quote)) == quote) { at += length(quote); quote = ""; kept = kept "\"\"" }
          else at++
          continue
        }
        if (char == "#") break
        if (char == "\"" || char == "\047") { quote = substr(text, at, 3) == char char char ? char char char : char; at += length(quote); continue }
        kept = kept char; at++
      }
      if (length(quote) == 1) quote = ""
      gsub(/^[ \t]+|[ \t]+$/, "", kept)
      if (kept ~ /\*\*|(^|[^A-Za-z0-9_])getattr([^A-Za-z0-9_]|$)/) print FILENAME "\t" kept "\t" FNR }' "$@"
}
cat > "$out/t.bzl" << 'END'
    x = "**" + '**' # **
    act = ctx.actions
    act.run(cmd, **extra)
def _zz(acts, cmd, extra): acts.run(cmd, **extra)
    ctx.actions.run(cmd_args(cmd, """
)
"""), **extra)
    getattr(ctx.actions, "run")(cmd, **extra)
    run = getattr
    doc = """a ** b
    getattr(x) \""" '''"""
    y = struct(**z)
END
spreads "$out/t.bzl" | sed "s#^$out/##" > "$out/spreads"
printf 't.bzl\t%s\n' 'act.run(cmd, **extra)	3' 'def _zz(acts, cmd, extra): acts.run(cmd, **extra)	4' '""), **extra)	7' \
  'getattr(ctx.actions, "")(cmd, **extra)	8' 'run = getattr	9' 'y = struct(**z)	12' > "$out/wanted"
same "$out/spreads" "$out/wanted"
# The `**` and `getattr` lines that review has read, as FILE<tab>TEXT<tab>REASON: a line that changes must be listed again, and an entry no line has fails.
cat > "$out/allowed" << 'END'
rules/fuzz.bzl	def fuzz_run(name, corpus = [], **kwargs):	a macro passes its attributes on to its rule; no action
rules/fuzz.bzl	_fuzz_run_rule(name = name, corpus = corpus, seconds = fuzz_seconds(), tier_runs = _tier_runs(), unnamed_seeds = [path for path in native.glob(_SEED_DIRS) if path not in corpus], **kwargs)	the same
rules/grade_open.bzl	def close_grade(grade, **more):	what the grade command prints beside the judgements, by name; no action
rules/mutate.bzl	cfg = struct(**cfg_pieces)	the settings of a mutant run, read by name; no action
rules/mutate.bzl	cfg = struct(baseline_runs = cfg_runs, **cfg_pieces)	the same
END
tracked 'rules/*.bzl' 'rules/*BUCK' 'native/*.bzl' 'native/*BUCK'
mapfile -t starlark < "$out/tracked"
spreads "${starlark[@]}" > "$out/spreads"
awk -F '\t' 'NR == FNR { allowed[$1 FS $2]; next } !(($1 FS $2) in allowed) { print $1 ":" $3 ": " $2 }' "$out/allowed" "$out/spreads" > "$out/left"
awk -F '\t' 'NR == FNR { found[$1 FS $2]; next } !(($1 FS $2) in found) { print "not in " $1 ": " $2 }' "$out/spreads" "$out/allowed" >> "$out/left"
none
sed -n '/gate_only_kinds\[\] = {/,/};/p' native/grade/event_log.c | strings | sort > "$out/gate-kinds"
tr ' ' '\n' <<< "$product_kinds" | grep . | sort > "$out/product-kinds"
comm -12 "$out/gate-kinds" "$out/product-kinds" > "$out/left"
none
sort -m "$out/gate-kinds" "$out/product-kinds" > "$out/listed-kinds"
git grep -nE '\bcategory *=|"category" *:' -- rules | category_kinds > "$out/kinds"
grep -v '^[a-z_0-9]*$' "$out/kinds" > "$out/left"
none
grep -x '[a-z_0-9]*' "$out/kinds" | sort -u > "$out/used-kinds"
same "$out/used-kinds" "$out/listed-kinds"

begin "the rules pass their scripts to the shell as text, so no product process can reach them (#542)"
# A shell started on a script file holds it open while the commands it starts run. Every string of rules/ and native/ that names a
# shell (a path ending in /sh, /bash, /dash or /env, or one of those names), wherever it stands, is listed below with the two words
# after it. The ones with "-c" get their script as text. The others start a shell on a script of this repository, in actions that
# run no product code: the compiles and links of the gate's own programs (native/c.bzl), the compile check of a catalog, which runs only
# the toolchain's compiler (rules/catalog_compile.sh), the checks of an Android library and an APK, the audits of what a program loads and of a shared object, which
# only read them (rules/needed_check.sh, rules/dl_check.sh, rules/shared_check.sh), the unpacking of a third-party archive, and the judges. Files outside rules/ and native/ (toolchains/, third_party/) run no product code and are not read here.
cat > "$out/shell-files" <<'EOF'
native/c.bzl "bash", ctx.attrs._compile, out.as_output
native/c.bzl "bash", ctx.attrs._link, out.as_output
native/check.bzl "/bin/sh", "-c", script
native/check.bzl "/bin/sh", "-c", script
rules/android.bzl "bash", ctx.attrs._check, ctx.attrs._readelf
rules/apk.bzl "bash", ctx.attrs._check, "--lib"
rules/apk.bzl "bash", ctx.attrs._java, _as_command
rules/apk.bzl "bash", ctx.attrs._lab, "--apk"
rules/apk.bzl "bash", ctx.attrs._pack, _as_command
rules/catalog_lock.bzl "/bin/sh", ctx.attrs._compile, confirm.as_output
rules/cov.bzl "/bin/sh", "-c", script
rules/ctest.bzl "/bin/sh", "-c", script
rules/fuzz_rule.bzl "/bin/sh", "-c", _run_script
rules/fuzz_rule.bzl "/bin/sh", "-c", check
rules/grade_callers.bzl "/bin/sh", "-c", _CHECK
rules/grade_callers.bzl "/bin/sh", "-c", _PLAN
rules/grade_callers.bzl "/bin/sh", "-c", _READ
rules/grade_open.bzl "/bin/sh", grade.wrapper, out.as_output
rules/grade_promises.bzl "/bin/sh", "-c", _COMPARE
rules/grade_promises.bzl "/bin/sh", "-c", _MANIFEST
rules/grade_promises.bzl "/bin/sh", "-c", _PREPROCESS
rules/grade_promises.bzl "/bin/sh", "-c", _PROOF
rules/model.bzl "/bin/sh", "-c", _CHECK
rules/model.bzl "/bin/sh", "-c", _CHECK
rules/model.bzl "/bin/sh", "-c", _RUN
rules/mutate.bzl "/bin/sh", "-c", script
rules/needed.bzl "bash", ctx.attrs._dl_check, ctx.attrs._nm_needed
rules/needed.bzl "bash", ctx.attrs._needed_check, ctx.attrs._objdump
rules/objection.bzl "/bin/sh", "-c", _SCRIPT
rules/perf.bzl "/bin/sh", "-c", script
rules/promise.bzl "/bin/sh", "-c", _CHECK
rules/promise.bzl "/bin/sh", "-c", _CHECK
rules/promise.bzl "/bin/sh", "-c", _PREPROCESS
rules/promise.bzl "/bin/sh", "-c", _RUN
rules/promise.bzl "/bin/sh", "-c", _TEXT
rules/shared.bzl "bash", ctx.attrs._check, ctx.attrs._objdump
rules/sim.bzl "/bin/sh", "-c", 'echo
rules/sim.bzl "/bin/sh", "-c", _run_script
rules/sim.bzl "/bin/sh", "-c", _soak_script
rules/sim.bzl "/bin/sh", "-c", cat
rules/sim.bzl "/bin/sh", "-c", check
rules/third_party.bzl "bash", ctx.attrs._unpack, archive
EOF
shell="[\"']((/[^\"' ]*)?/((ba|da)?sh|env)|(ba|da)?sh|env)[\"']"
for file in $(git ls-files 'rules/*.bzl' 'native/*.bzl'); do
  tr '\n' ' ' < "$file" | tr -s ' ' | grep -oE "$shell([][(),+ ]+[^][(),+ ]+){0,2}" | sed "s|^|$file |"
done | sort > "$out/shells"
same "$out/shell-files" "$out/shells"
# No action makes a written file executable, and no script text sources or runs a file (`. "$0"`, `source`, `exec`, `sh "$1"`).
git grep -nE 'is_executable[[:space:]]*=' -- 'rules/*.bzl' 'native/*.bzl' > "$out/left"
git grep -nE "(^|[^[:alnum:]_./-])(\.|source|exec|(ba|da)?sh) +\\\\?[\"']?(\\$|/|\./)" -- 'rules/*.bzl' 'native/*.bzl' >> "$out/left"
none

begin "sim/inv/wire_consts.h has the constants of policy/sim_constants.toml"
awk '/^\[[A-Z0-9_]+\]$/ { name = substr($0, 2, length($0) - 2) } /^value = / { print name, $3 }' policy/sim_constants.toml | sort > "$out/policy"
sed -nE 's/^    WIRE_([A-Z_0-9]+) = (0x[0-9A-Fa-f]+|[0-9]+),$/\1 \2/p' sim/inv/wire_consts.h | sort > "$out/header"
same "$out/policy" "$out/header"
[ "$(grep -c '^source = "....................' policy/sim_constants.toml)" = "$(wc -l < "$out/policy")" ] || fail "a constant without its source"

begin "the recordings of the wire are the ones that were taken, without an address"
(cd selftest/sim/data && sha256sum --quiet --strict -c SHA256SUMS) || fail "$CUR"
sed 's/^\([0-9a-f]*\)  \(.*\)$/\2 (sha256 \1)/' selftest/sim/data/SHA256SUMS | while IFS= read -r text; do
  grep -qF "$text" sim/inv/tests/fixtures_data.h || echo "sim/inv/tests/fixtures_data.h does not name $text"
done > "$out/left"
none
tracked 'selftest/sim/data/*.json'
[ "$(wc -l < "$out/tracked")" = "$(wc -l < selftest/sim/data/SHA256SUMS)" ] || fail "a recording without its sum"
grep -nE '[0-9]{1,3}(\.[0-9]{1,3}){3}' selftest/sim/data/* sim/inv/tests/fixtures_data.* && fail "an address is in the recordings"

begin "each tripwire is whole, and each gate has one or a line in docs/tripwires.md"
tracked 'tripwires/*/expect.json'
while IFS= read -r expect; do
  for file in product.toml policy.toml expected-tests.json task.toml edit.sh; do [ -f "$(dirname "$expect")/$file" ] || echo "$(dirname "$expect") has no $file"; done
  jq -er '.fail | keys[]' "$expect" >> "$out/covered" || echo "$expect expects nothing"
done < "$out/tracked" > "$out/left"
[ -s "$out/covered" ] && [ -s gate/order.txt ] || die "no gate"
grep -vxFf gate/order.txt "$out/covered" | sed 's/$/ is not a gate/' >> "$out/left"
while IFS= read -r gate; do grep -qxF -- "$gate" "$out/covered" || grep -qF -- "\`$gate\`" docs/tripwires.md || echo "nothing about $gate"; done < gate/order.txt >> "$out/left"
none

begin "each witness is a directory of files and the list of them"
tracked 'canaries/*/witness/*' 'tripwires/*/witness/*'
sed -E 's#^((canaries|tripwires)/[^/]*/witness)/([^/]*).*#\1 \3#' "$out/tracked" | sort -u | awk '{ has[$1] = has[$1] " " $2 } END { for (w in has) print w has[w] }' | grep -v ' files witness\.toml$' > "$out/left"
none

begin "every selftest is run: by tools/validate.sh, or by one that is"
sed -nE 's/^(root_lane|other_lanes)=\((.*)\)$/\2/p' tools/validate.sh | tr ' ' '\n' | sort > "$out/run"
[ "$(wc -l < "$out/run")" -gt 10 ] || die "tools/validate.sh names no selftests"
git ls-files -- 'selftest/*.sh' ':!selftest/*/*' | sed -E 's#^selftest/(.*)\.sh$#\1#' | sort > "$out/there"
comm -23 "$out/run" "$out/there" | sed 's/$/ is not there/' > "$out/left"
comm -13 "$out/run" "$out/there" | while IFS= read -r name; do
  grep -lE "^[^#]*\\bselftest/$name\\.sh\\b" selftest/*.sh | grep -vxF "selftest/$name.sh" > /dev/null || echo "nothing runs selftest/$name.sh"
done >> "$out/left"
none

begin "an exception is for its own file and its own text: these lines are not excepted"
n=native d=docs g=gate
printf '%s\n' "$n/tests/changed_more:1:#!/usr/bin/perl" "$n/tests/replay_more:5:perl -e \"\$runner\"" "$d/gamma.md:1:$g/programs" > "$out/foreign"
printf '%s\n' 'native/tests/cases/tool/random-mutate_gen.cases:9:echo "Python said: "; python3 -c 1' \
  'native/tests/cases/scan/random-trees.cases:9:The C refuses a syntax tree that clang never writes (scan/README.md). Python said: x; python3 -c 1' > "$out/foreign.python"
{ excepted . < "$out/foreign"; excepted "$words" < "$out/foreign.python"; } 3> /dev/null > "$out/kept"
cat "$out/foreign" "$out/foreign.python" | grep -vxF -f "$out/kept" > "$out/left"
none

begin "each container starts from an image that is already here: every docker run and docker create says --pull=never"
tracked '*'
mapfile -t files < "$out/tracked"
mapfile -t files < <(scripts "${files[@]}")
unpulled "${files[@]}" > "$out/found"
# what the check finds that starts no container: FILE, TEXT, and why
cat > "$out/pulls" <<'END'
tools/buck2-auto	docker network create "$(container_name store-net)"	a network, from no image
tools/buck2-auto	docker network create --internal	a network, from no image
tools/buck2-auto	|| fail "docker create failed:	the text of an error
tools/buck2-auto	|| fail "docker create of the worker failed:	the text of an error
selftest/files.sh	docker	this check's own text and its cases
tools/worker-image/build.sh	|| docker buildx create --name "$builder"	the BuildKit builder, from its image pinned by digest; buildx create has no --pull
END
awk -F '\t' 'NR == FNR { file[NR] = $1; text[NR] = $2; n = NR; next }
  { for (i = 1; i <= n; i++) if (index($0, file[i] ":") == 1 && index($0, text[i])) { used[i] = 1; next }; print }
  END { for (i = 1; i <= n; i++) if (!used[i]) print "the exception " file[i] " " text[i] " finds nothing" }' "$out/pulls" "$out/found" > "$out/left"
none

begin "the check of docker run and docker create finds a call whatever comes before docker, a flag only in a comment, and a script without .sh"
mkdir -p "$out/pull"
printf '#!/bin/sh\nif docker run --rm image true; then :; fi\nsudo docker create image\n! timeout 9 docker run image\n' > "$out/pull/words.sh"
printf '#!/bin/sh\ndocker run --rm image true # --pull=never\n# docker run image\n' > "$out/pull/comment.sh"
printf '#!/bin/bash\ndocker run --rm image true\n' > "$out/pull/noext"
printf 'docker run --rm image true\n' > "$out/pull/data"
printf '#!/bin/sh\ndocker run \\\n  --pull=never image\ndocker image inspect image\n' > "$out/pull/good.sh"
(cd "$out/pull" && mapfile -t files < <(scripts comment.sh data good.sh noext words.sh) && unpulled "${files[@]}") > "$out/pull/found"
printf '%s\n' 'comment.sh:2:docker run --rm image true ' 'noext:2:docker run --rm image true' 'words.sh:2:if docker run --rm image true; then :; fi' \
  'words.sh:3:sudo docker create image' 'words.sh:4:! timeout 9 docker run image' > "$out/wanted"
same "$out/wanted" "$out/pull/found"

begin "a text for the prover is written only by the script of rules/flavours.bzl, which compares all flavours (#879)"
# hand_made FILE: whether it has a compiler only preprocess, or takes the compile command of a library apart. An option of grep or sed is none
hand_made() {
  sed -E 's/\b(grep|sed)( +-[A-Za-z]+)* +-[A-Za-z]*E[A-Za-z]*//g' "$1" |
    awk -v file="$1" '/(^|[^[:alnum:]_-])(-E|--preprocess|-save-temps)([^[:alnum:]_-]|$)/ { print file, "preprocesses" } /compile_cmd/ { print file, "command" }' | sort -u
}
printf '%s\n' '    ctx.actions.run(cmd_args(command, "-E", "-o", out.as_output()), category = "promise_preprocess")' "  sed -E 's/a/b/' | grep -vE x" > "$out/made.bzl"
[ "$(hand_made "$out/made.bzl")" = "$out/made.bzl preprocesses" ] || fail "$CUR: a planted text is not found"
# The others make the text of a catalog, a constant and the facts, which no prover reads.
printf '%s\n' 'rules/catalog_lock.bzl command' 'rules/catalog_lock.bzl preprocesses' 'rules/constants.bzl command' 'rules/facts.bzl command' 'rules/facts.bzl preprocesses' \
  'rules/flavours.bzl command' 'rules/flavours.bzl preprocesses' > "$out/wanted"
tracked 'rules/*.bzl'
while IFS= read -r file; do hand_made "$file"; done < "$out/tracked" > "$out/found"
same "$out/wanted" "$out/found"

begin "rules/grade_exports.bzl says of every kind of rule what its targets hand to code outside of the product, and names each once (#874)"
# exported_kinds FILE: the names in its three tables
exported_kinds() { sed -n '/^EXPORTS_BY_LIST = /,/^def /p' "$1" | sed '/^#/d; /^def /d; s/: *"[^"]*"/:/g' | grep -oE '"[A-Za-z0-9_]+"(:|,|\])' | tr -d '":,]' | sort; }
# made_kinds FILE...: every rule that the files define, every rule of Buck2 that their macros use, and every name that they load from the prelude and
# that is not written like a provider
made_kinds() {
  { grep -ohE '^[A-Za-z0-9_]+ *= *rule *\(' "$@" | sed -E 's/ *=.*//'
    grep -ohE '\bnative\.[A-Za-z0-9_]+ *\(' "$@" | sed -E 's/^native\.//; s/ *\($//' | grep -vxE 'get_cell_name|glob|package_name'
    cat "$@" | tr '\n' ' ' | grep -oE 'load *\( *"@?prelude//[^)]*\)' | grep -oE '"[A-Za-z0-9_]+"' | tr -d '"' | grep -vE '^[A-Z]'; } | sort -u
}
printf '%s\n' 'EXPORTS_BY_LIST = {"listed": "names"}' '# "said"' 'EXPORTS_ALL = ["whole"]' 'EXPORTS_NONE = [' '    "_hidden",' '    "none64",' '    "taken",' ']' 'def _check():' '    "after",' > "$out/table.bzl"
printf '%s\n' 'load("@prelude//some:types.bzl", "SomeInfo")' 'load(' '    "@prelude//some:rules.bzl",' '    "OtherInfo",' '    other = "taken",' ')' '_hidden = rule (' 'listed = rule(impl = _impl)' \
  'none64 = rule(' 'def macro(name):' '    native.whole(name = native.package_name())' > "$out/made.bzl"
printf '%s\n' _hidden listed none64 taken whole > "$out/wanted"
exported_kinds "$out/table.bzl" > "$out/found"
same "$out/wanted" "$out/found"
made_kinds "$out/made.bzl" > "$out/found"
same "$out/wanted" "$out/found"
tracked 'rules/*.bzl'
mapfile -t files < "$out/tracked"
made_kinds "${files[@]}" > "$out/wanted"
exported_kinds rules/grade_exports.bzl > "$out/found"
same "$out/wanted" "$out/found"

[ "$failures" = 0 ] || { echo "selftest/files.sh: $failures failures" >&2; exit 1; }
echo "ALL CHECKS PASSED ($step)"
