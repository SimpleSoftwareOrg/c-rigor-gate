# The words of every command that writes a text for the prover beside those of the objects that the build links, as `buck2 aquery` shows both.
# Input: one document, with `cmd`, `category` and `identifier` of each action. Gives a list of sentences, empty when all is the same.
#   --argjson modules [SOURCE]...   sources of a module: the flavours of their texts are exactly those of their objects
#   --argjson kinds {CATEGORY: N}   how many actions there are of each category that writes a text

# These words may differ, and nothing else.
def of_object: . as $words | index("-o") as $at | if $at == null then error("an object without -o") else $words[:$at] + $words[$at + 2:] end; # where the object goes
def of_proof: map(select(. != "-DCTEST_PROMISE_PROVE")); # the macros of ctest/promise.h are empty for the prover; the runner compares both texts
# `-E -o TEXT` is added by the script of rules/flavours.bzl to every command.

def words: .[1:-1] | split(", ");
def source: index("-c") as $at | if $at == null then error("a command without -c") else .[$at + 1] end;
def objects: [.[] | select(.category == "c_compile") | .cmd | words | of_object | {source: source, words: .}];
# The script of rules/promise.bzl, its name, where the text goes, the flavours and the command. Nothing for an action of any other form.
def parts: [(.cmd // "") | capture("(?s)\\nflavoured \"\\$out\" \"\\$@\" \\|\\| [^,]*, (preprocess|text)\\.sh, (?<words>.*)\\]$").words | split(", ")];
def makers: [.[] | select(.category | IN($kinds | keys[])) | {name: (.category + " " + (.identifier // "")), proof: (.category == "promise_preprocess" or ((.identifier // "") | startswith("prove "))), parts: parts}];
def texts: [makers[] | . as $maker | .parts[] as $all
  | ($all[2:] | if $maker.proof then of_proof else . end) as $command
  | {name: $maker.name, source: ($command | source),
     commands: [("", ($all[1] | split(";")[:-1][])) as $flags | $command | map(if . == "@flavour@" then ($flags | split(" ")[]) else . end)]}];
def strangers: .[] | select((.category // "") | IN($kinds | keys[]) | not) | select((.cmd // "") | test("[\\[ ]-E[ ,\\]]")) | "\(.category) \(.identifier // ""): a text that no kind has";

objects as $objects | texts as $texts
| ([.[] | .category // empty | select(IN($kinds | keys[]))] | group_by(.) | map({key: .[0], value: length}) | from_entries) as $seen
| [(if $objects == [] or $texts == [] then "nothing to compare: \($objects | length) objects, \($texts | length) texts" else empty end), strangers,
   (makers[] | select(.parts == []) | "\(.name): not made by the script of rules/flavours.bzl"),
   (if $seen == $kinds then empty else "the actions that write a text are \($seen), not \($kinds)" end),
   ($texts[] as $text | [$objects[] | select(.source == $text.source) | .words] as $linked
    | (if $linked == [] then "\($text.name): no object of \($text.source)" else empty end),
      ($linked[] as $one | if ($text.commands | index([$one])) != null then empty
       else "\($text.name): an object of \($text.source) has \($one - $text.commands[0]), the text has \($text.commands[0] - $one)" end),
      (if ($text.source | IN($modules[])) and ($text.commands | sort) != ($linked | sort) then "\($text.name): \($text.commands | length) texts, \($linked | length) objects" else empty end))]
