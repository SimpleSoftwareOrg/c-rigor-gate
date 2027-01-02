#!/bin/bash
# tools/mutants.sh: mutation testing of one library of a product, outside a grade (docs/mutants-list.md). The list of changes that no test noticed is for
# a person to read. It judges nobody: only what could not be measured is an error. Three commands; after the plan the product builds the target:
#   choose FOLDERS TARGETS NUMBER   prints the library whose turn it is: FOLDERS has a folder on each line, and the libraries below them that have sources of
#                                their own and a test in their package take turns, by NUMBER. What a rule makes has no turn: a name with "__" or "[",
#                                a source with "[". A library of more than five sources takes its turns in parts: //pkg:name@2 is its second five.
#   plan ROOT TARGETS MODULE     writes ROOT/grade/<cell>/gate-mutants/BUCK, one c_mutants of MODULE (//pkg:name, or a part of it) with the tests
#                                that stand in its package or name it themselves, and prints the target. TARGETS: Buck2's `uquery --json --output-attribute
#                                '^(buck.type|srcs|deps|exported_deps)$' 'kind("^(cxx_library|cxx_test)$", //...)'`.
#                                Beside BUCK it writes left.txt, the tests that do not run, each with "library" (a library of it clashes with another) or
#                                "number" (more than 32).
#   report RIGOR MODULE REPORT [LEFT]   prints the list as Markdown: REPORT is the target's report.json, RIGOR the program of the gate that judges,
#                                LEFT the left.txt of the plan, whose tests the list names.
# Exit: 0 written, 2 cannot do it.
set -Eeuo pipefail
export LC_ALL=C
refuse() { echo "mutants: error: $1" >&2; exit 2; }
trap 'refuse "line $LINENO did not finish"' ERR
[ $# = 4 ] || [ "${1:-}:$#" = report:5 ] || refuse "choose FOLDERS TARGETS NUMBER, plan ROOT TARGETS MODULE, or report RIGOR MODULE REPORT [LEFT]"

# of a library in TARGETS: its sources as its package names them, without what a rule makes, and the parts they are changed in
# shellcheck disable=SC2016 # the words with $ are of jq
parts='def files($label): ($label | sub(":.*"; "") | if endswith("//") then . else . + "/" end) as $folder
    | [.srcs // [] | .. | strings | select(startswith($folder)) | ltrimstr($folder)] | unique;
  def parts($label): files($label) as $all | [range(0; $all | length; 5) as $first | $all[$first:$first + 5]];
  def uses: [.deps // [], .exported_deps // [] | .[] | strings];
  def reached($all; $from): {seen: {}, next: [$from]} | until(.next == []; .seen as $seen | [.next | unique[] | select(in($seen) | not)] as $new
    | .seen += ($new | map({(.): true}) | add // {}) | .next = [$new[] | $all[.] // {} | uses[]]) | .seen | keys;
  # the tests of a library: in its package, or with its name; and all that they reach
  def tests($all; $label): ($label | sub(":.*"; ":")) as $package | $all | to_entries[]
    | select(.value."buck.type" == "cxx_test" and (.key | test("__bin$") | not))
    | select((.key | startswith($package)) or (.value | uses | index($label) != null))
    | .key as $test | {$test, reached: reached($all; $test)} | select(.reached | index($label));'

choose() { # choose FOLDERS TARGETS NUMBER
  [[ "$3" =~ ^[0-9]{1,15}$ ]] || refuse "the number is $3"
  jq -r --rawfile folders "$1" --argjson number "$((10#$3))" "$parts"'
    . as $all | def folder: sub("^[^/]*//"; "") | sub(":.*"; "");
    def below($one): folder + "/" | startswith($one + "/");
    ([to_entries[] | select(.value."buck.type" == "cxx_test") | {(.key | folder): true}] | add // {}) as $tested
    | [to_entries[] | select(.value."buck.type" == "cxx_library" and $tested[.key | folder] and (.key | sub(".*:"; "") | test("__|\\[") | not))
        | select([.value.srcs // [] | .. | strings] | length > 0 and all(test("(^|/)tests/|\\[") | not)) | .key] | sort as $libraries
    | [$folders | split("\n")[] | select(test("^(#|$)") | not)] as $wanted
    | if $wanted == [] then error("no folder") else . end
    | ($wanted[] | . as $one | select(any($libraries[]; below($one)) | not) | error("no library with a test below " + $one)),
      ([$libraries[] | select(. as $library | any($wanted[]; . as $one | $library | below($one)))
          | if [limit(1; tests($all; .))] == [] then ("no turn, for no test uses it: " + sub("^[^/]*"; "") + "\n" | stderr | empty) else . end]
        | if . == [] then error("no library with a test of its own") else . end
        | map(. as $library | ($all[.] | parts($library) | length) as $count | if $count < 2 then . else . + "@" + (range(1; $count + 1) | tostring) end)
        | .[$number % length] | sub("^[^/]*"; ""))' "$2" ||
    refuse "no library to choose"
}

plan() { # plan ROOT TARGETS MODULE
  local made folder left module="$3" part=""
  if [[ "$3" =~ ^(.*)@([1-9][0-9]{0,3})$ ]]; then module="${BASH_REMATCH[1]}" part="${BASH_REMATCH[2]}"; fi
  made="$(jq -r --arg module "$module" --arg part "$part" "$parts"'
    . as $all | (keys[0] // error("no target") | sub("//.*"; "")) as $cell | ($cell + $module) as $label
    | if $all[$label]."buck.type" != "cxx_library" then error("no library " + $module) else . end
    | (if $part == "" then [] else $all[$label] | parts($label)[($part | tonumber) - 1] // error($module + " has no part " + $part) end) as $only
    | def short: if startswith($cell + "//") then .[($cell | length):] else sub("^root//"; "gate//") end;
      ($label | sub(":.*"; ":")) as $package
    | [tests($all; $label)]
        # All tests are linked with the libraries of all. Two libraries of one source, built in two ways, define the same names, and the second test
        # would get the library of the first: it stays out. The tests of the package come first.
        | sort_by((.test | startswith($package) | not), .test)
        | reduce .[] as $one ({kept: [], apart: [], owner: {}}; .owner as $owner
          | [$one.reached[] | select($all[.]."buck.type" == "cxx_library") | . as $library
            | $all[.].srcs // [] | .. | strings | {source: ., $library}] as $built
          | if any($built[]; .library != ($owner[.source] // .library)) then .apart += [$one.test]
            else .kept += [$one] | .owner += ($built | map({(.source): .library}) | add // {}) end)
        | .kept[:32] as $tests
        | [(.apart[] | "library " + short), (.kept[32:][] | "number " + (.test | short))] as $left
    | if $tests == [] then error("no test uses " + $module) else . end
    | [$tests[] | .test as $test | .reached[] | select(. != $label and . != $test and (sub("^root//"; "gate//") != "gate//ctest:ctest"))
        | select((startswith($cell + "//") | not) or $all[.]."buck.type" == "cxx_library") | select(test("^toolchains//|^prelude//") | not) | short] as $deps
    | "\($cell)\n\($left | join(","))\nload(\"@gate//rules:c.bzl\", \"c_mutants\")\n\nc_mutants(\n    name = \"mutants\",\n    module = \($module | tojson),\n"
      + "    tests = \([$tests[].test | short] | unique | tojson),\n    deps = \($deps | unique | tojson),\n"
      + (if $only == [] then "" else "    only = \($only | tojson),\n" end) + ")"' \
    "$2")" || refuse "no plan for $3"
  folder="$1/grade/${made%%$'\n'*}/gate-mutants"
  [ ! -e "$folder/BUCK" ] || refuse "$folder/BUCK is there already"
  mkdir -p -- "$folder"
  left="${made#*$'\n'}"
  printf '%s\n' "${left#*$'\n'}" > "$folder/BUCK"
  printf '%s\n' "${left%%$'\n'*}" | tr , '\n' > "$folder/left.txt"
  echo "${made%%$'\n'*}//grade/${made%%$'\n'*}/gate-mutants:mutants"
}

left_out() { # left_out LEFT: the tests that did not run
  local why names
  [ -n "$1" ] || { printf '\nNo file left.txt was given: the plan may have left out more tests.\n'; return; }
  for why in "library A library of it is built from the same source as another one, with other settings" "number At most 32 tests run"; do
    [ -s "$1" ] || continue
    names="$(sed -n "s/^${why%% *} //p" "$1")"
    [ -n "$names" ] || continue
    printf '\n%s. So these %s did not run: %s\n' "${why#* }" "$(wc -l <<< "$names")" "$(paste -sd' ' <<< "$names")"
  done
}

report() { # report RIGOR MODULE REPORT
  local code=0 module="$2" whole=true
  if [[ "$2" =~ ^(.*)@[1-9][0-9]{0,3}$ ]]; then module="${BASH_REMATCH[1]}" whole=false; fi
  work="$(mktemp -d)"
  trap 'rm -rf -- "$work"' EXIT
  mkdir "$work/reports"
  [ -z "${4:-}" ] || [ -f "$4" ] || refuse "no file $4, so nobody knows which tests were left out"
  jq -e --arg module "$module" --argjson whole "$whole" '($module | ltrimstr("//") | sub(":.*"; "/") | ltrimstr("/")) as $package
    | if (.mutants | length) == 0 and ($whole or any(.sources[].functions[]?; true)) then error("no change was tried") else . end
    | if (.sources | length) > 0 and all(.sources[].file; startswith($package) and (test("^/|(^|/)[.][.](/|$)") | not)) then .label = $module
      else error("its files are not those of " + $module) end' "$3" > "$work/reports/one.json" || refuse "$3 is no report of $2"
  if ! jq -e '.mutants | length > 0' "$work/reports/one.json" > "$work/said"; then
    printf '### %s: nothing that can be changed%s\n' "$2" "$(jq -r '[.sources[].skipped[]? | .name] | if . == [] then "" else
      ", and \(length) functions were skipped: " + (.[:20] | join(", ")) + (if length > 20 then ", ..." else "" end) end' "$work/reports/one.json")"
    return
  fi
  printf '[module."%s"]\n' "$module" > "$work/policy.toml"
  "$1" mutants --results "$work/reports" --policy "$work/policy.toml" --product-cell "$(jq -r '.cell // "product"' "$3")" --out "$work/out.json" \
    > "$work/said" 2>&1 || code=$?
  [ "$code" = 0 ] || [ "$code" = 1 ] || refuse "the judge ended with $code: $(tail -n 3 "$work/said")"
  jq -r -e --arg module "$module" --arg name "$2" --argjson tests "$(jq '.tests // [] | length' "$work/reports/one.json")" '
    def cell: gsub("[\r\n]+ *"; " ") | gsub("\\|"; "\\|") | gsub("`"; "'"'"'") | if length > 90 then .[:87] + "..." else . end | "`" + . + "`";
    def rules: group_by(.rule) | map("\(.[0].rule) \(length)") | join(", ");
    # what says something about the tests; any other finding says that the measurement is not whole
    ["survived-mutant", "crash-kill-ratio", "crash-only-function", "macro-hidden-code", "no-assert-kill-function", "no-mutable-token", "unmutated-function",
      "unviable-ratio"] as $known
    | [.findings[] | select(.rule | IN($known[]) | not)] as $broken
    | if $broken != [] then error("not measured: " + ($broken | rules)) else . end
    | [.findings[] | select(.rule != "survived-mutant")] as $besides
    | .metadata.modules[$module].verdicts as $verdicts | [.findings[] | select(.rule == "survived-mutant")] | sort_by(.file, .line) as $left
    | "### \($name): \($left | length) changes that no test noticed\n",
      ($verdicts | to_entries | map(select(.value | numbers)) | map("\(.key) \(.value)") | join(", ")), "",
      "\($tests) tests ran: those in the package of the library and those that name it. Tests further away might notice more.\n",
      if $besides == [] then empty else "The judge says besides (docs/mutate.md): \($besides | rules).\n" end,
      if $left == [] then empty else "| where | function | written | changed to |", "|---|---|---|---|",
        ($left[:60][] | "| \(.file | sub(".*/"; "")):\(.line) | \(.function) | \(.original | tostring | cell) | \(.replacement | tostring | cell) |"),
        (if ($left | length) > 60 then "\n\(($left | length) - 60) more stand in the report." else empty end) end' "$work/out.json" ||
    refuse "no list from the answer of the judge"
  left_out "${4:-}"
}

case "$1" in
  choose | plan | report) "$@" ;;
  *) refuse "no command $1" ;;
esac
