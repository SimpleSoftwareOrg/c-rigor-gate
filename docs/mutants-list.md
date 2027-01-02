# Changes that no test noticed (`tools/mutants.sh`)

Mutation testing breaks one place of a library on purpose and runs its tests. When all still pass, no test looks at that place. In a grade this blocks ([mutate.md](mutate.md)). A product that does not run a grade can have the list: one library at a time, for a person or an agent to read. Many of the changes do not matter, so a list must never turn a build red. It is red only when the measurement itself did not work.

```sh
buck2 uquery --json --output-attribute '^(buck.type|srcs|deps|exported_deps)$' 'kind("^(cxx_library|cxx_test)$", //...)' > targets.json
module="$(tools/mutants.sh choose FOLDERS targets.json "$number")"
target="$(tools/mutants.sh plan . targets.json "$module")"
buck2 build -c "rigor.grade_root=${target%%//*}//grade" -c rigor.mutants_list=1 --target-platforms toolchains//:linux_release "$target" --show-full-output
tools/mutants.sh report RIGOR "$module" report.json grade/<cell>/gate-mutants/left.txt
```

- `choose` prints the library whose turn it is. FOLDERS has a folder of the product on each line; the libraries below them that have sources of their own
  and a test in their package take turns. A folder without such a library is an error. What a rule makes has no turn: a library with `__` or `[` in its name, or with `[` in a source.
  A library of more than five sources takes its turns in parts: `//pkg:name@2` is its second five, in the order of their names. A source of 200 lines has about 250 changes, and a library of 50 sources at once was too much for a hosted machine with four cores. `plan` and `report` take the same name.
- `plan` writes `grade/<cell>/gate-mutants/BUCK` with one `c_mutants` and prints the target. It takes the tests in the package of the library, and the tests elsewhere that name the library themselves. All of them are linked with the libraries of all, so a test stays out when one of its libraries is built from the same source as another one's, with other settings: they define the same names. The tests of the package go first. At most 32 tests run: each change is linked and run with every one of them until one notices it. `left.txt` beside the BUCK file holds the tests that do not run, and `report` names them when it gets that file. Take the folder away afterwards, and never commit it.
- `rigor.mutants_list` lets this target use the test kits that are closed to other folders. A grade does not set it, and a product cannot set it in a grade. `only` of `c_mutants`, the sources of a part, is refused without it: a grade always changes the whole library.
- `report` prints Markdown: how many changes were noticed, and up to 60 that were not, each with its place. RIGOR is the program of `gate//toolchains:judge`. The rest stands in `report.json`. Findings that say something about the tests or the code, `crash-kill-ratio` for instance, are counted in a line of their own.
  Every other finding of the judge means that the measurement is not whole: unchanged tests that are red, changes of which none compiles, a run that is missing. Then there is no list, and the exit is 2. So is it when the files of the report are not in the package of MODULE.

On a hosted Ubuntu machine turn its crash reporter off first (`sudo sysctl -w kernel.core_pattern=core`). The kernel starts it for every test that crashes, also with a core limit of 0, and the changes crash many tests: in ten minutes the reporters took all 16 GB, and GitHub stopped the machine.

Exit 0: written; 2: it could not be done, or no change was tried. Only a part whose sources hold no function may have nothing that can be changed.

## What it does not say

- Which of two libraries in one package the report is from, or whether it is from a package below: only the folder is compared.
- Which part a report is from: `report` prints the name it is given.
- Whether a test notices another value of a constant in a header: the list does not change those, a grade does ([mutate.md](mutate.md), "Header constants"). Each of them builds every object again that uses it: for five sources of a library that 33 test programs use, that was more than 15,000 builds.
- Whether a change matters. A rounding constant one higher can be as good as the old one.
- Whether a test further away would notice: a test that reaches the library only through another one is not run.
