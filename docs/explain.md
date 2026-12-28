# `rigor explain`: what a rule means and how to repair a finding

A finding says what is wrong and where. `rigor explain` says what its rule means and how to put it right (#860).

```sh
gate/rigor explain magic-literal              # one rule, or several
gate/rigor explain --result WORK/results      # one entry for each rule found in the results of a grade, or in one result file
```
```
magic-literal (structure)
  meaning: The code has a number other than 0 and 1 without a name.
  repair: Give the number a name that says what it is, with an enumerator or a `static const` object, and use the name.
```
The names in parentheses are the gates that report the rule.

With `--result` each entry starts with `error` or `info`: the rules with an error come first, then those that are only information,
each group in alphabetical order and each rule once. A result without findings prints `no findings`. A directory stands for every
`*.json` directly in it, and all of them must be results of a gate (`{"gate", "findings", ...}`, [gate.md](gate.md)); a verdict is none.

| Exit | When |
|---|---|
| 0 | every rule was explained, or there was none to explain |
| 2 | a rule that the table does not have (the others are printed, and the message names it), a result that is damaged, missing or no result, a directory without a `*.json`, a damaged table, or neither rules nor `--result`, or both |

It judges nothing: the exit code does not depend on whether a result is PASS or FAIL.

## The table
`gate/rule-texts.toml` has one table `[rule.NAME]` for each rule, with `gates`, `meaning` and `repair`. The program reads it from the
gate's directory, beside `gate/allowed_signers`. The text is **not** part of a finding, a result or a verdict: these are hashed, and a
better sentence must not change them.

A repair changes the product. It proposes no suppression, no baseline, no approval and no weaker test. Where a policy key exists for
legitimate cases, the repair names it only after "If the owner has decided that ...". Where the right repair depends on more than two
sentences can say, it names the document and the section to read. Rules of severity `info` have an entry too, mostly "Nothing to repair."

**A new rule brings its entry in the same pull request**, because `native/tests/command/explain_rules` asks for it.

## Running the cost measurement

The cost measurement compares each rule with and without its explanation. Give the runner an agent command, a token reader, a compiler, include roots and a records folder, all from outside this repository:

    selftest/explain_cost/run --agent COMMAND --tokens PROGRAM --compiler PATH --include DIR --records DIR [--only RULE] [--runs N] [--jobs N] [--again-invalid]

The agent gets only the module files and a `check` client; `check` asks the runner for the gate's result over a pair of pipes, and the no-text way carries no explanation. The pipes and the gate's answers are in a folder that holds nothing else, and the hidden probe and policy stay in the repository until the grade. A task carries the headers its rule text names. An agent command that exits 76 records a run that left its folder: it counts in neither green nor red, and `--again-invalid` repeats such runs. `selftest/explain_cost/report --records DIR` writes a Markdown table and a JSON file. `selftest/explain_cost/self-test OUT_DIR` runs the tasks, repairs, prompts and stand-in agents.

## What holds it to the judges
`native/tests/command/explain_rules` (in `native/tools/test.sh`, part 1) reads the strings of the `.c` files of `native/src`, `native/command` and
`native/grade`. Every string of two or more words joined by hyphens, and every single word that is the second or third argument of a
function whose name ends in `finding`, is an entry of the table or a name in `native/tests/command/not_rules.txt`, which lists the strings that are
no rules (reasons, pattern ids, gates, files). The few rules that neither form finds are listed in the test with the text of the source that makes them.
It is red for a rule without an entry, an entry without a rule, a name in `not_rules.txt` that no source has, an unknown gate, and a repair that
names a suppression, a baseline, an approval or a policy key without the owner. Its red cases run on changed copies of the sources.

What it does not see:
- a new rule of a single word that reaches a finding through a table or a variable: give a rule a name of two words;
- whether a string is really reported: an entry stays green while its name stands in a source for another reason;
- whether `gates` lists every gate that reports the rule, and whether the sentences are true. A reviewer reads them against the judge.
