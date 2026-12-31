# The structure debt of a product, without Buck2: `tools/debt.sh`

A product that pays off its structure debt in steps needs to know, after each change, whether it added a finding of the
`structure` gate ([structure.md](structure.md)). A grade answers that, but it builds every mode on the farm. `tools/debt.sh`
measures with the same programs, on the product's own machine, in minutes, and compares the findings with a baseline the
product keeps. It is a ratchet for the product's work, not a grade: what it says is not signed and decides nothing.

## Running it
From the product's root, with a gate checkout whose programs `native/tools/cc_build.sh release` built:

```sh
export RIGOR_GATE_DIR=../gate RIGOR_CLANG=.../bin/clang-19 RIGOR_SYSROOT=.../sysroot
bash ../gate/tools/debt.sh --write-baseline debt.tsv lib apps
bash ../gate/tools/debt.sh --baseline debt.tsv lib apps
```

It needs bash (4.4 or later) and jq; under another shell it stops and says so.

| Input | What |
|---|---|
| `PACKAGE...` | directories of the product; every `BUCK` file below them is read |
| `RIGOR_GATE_DIR` | the gate checkout: its programs (`out/release`, or `RIGOR_PROGRAMS`), its `rules/c.bzl` and its headers (`ctest`, `rt`, the vendored libraries). It need not be the gate the product pins |
| `RIGOR_CLANG`, `RIGOR_SYSROOT` | the gate's pinned clang 19.1.7 and sysroot (`toolchains//:llvm`, `toolchains//:sysroot`); another clang is refused |
| `RIGOR_MBEDTLS` | the root of the pinned mbedTLS sources, for a product that includes them |
| `--baseline FILE` | print only the findings beyond it |
| `--write-baseline FILE` | write this run's keys |
| `--info RULE` | count and list the info findings of `RULE` too (for example `indirect-untyped-fallback`, with its `reason`); errors are always counted |
| `--without RULE` | leave a rule out |
| `--policy FILE` | the gate's `policy.toml` of the product (its `callbacks`, `cast_module`, `allow_unions`); default an empty policy |
| `--batch N` | targets per judge run (default 40), which keeps a run of a large product small |
| `--jobs N` | scans, targets to combine and judge runs at a time (default 3) |
| `--cell NAME` | the product's cell name (default: the name of its directory) |
| `--findings FILE` | write every finding of the run to `FILE`, one JSON object a line (`rule`, `severity`, `file`, `line`, `function`, ...), whatever the baseline holds; a file that cannot be written changes neither the output nor the exit |
| `--work DIR` | keep the scans |
| `--reuse DIR` | `DIR` is the `--work` of an earlier run over another state of the product: a scan whose files are all the same is taken from it. The findings are those of a run without it |

## What it does
1. **Targets.** `tools/debt_buck.awk` reads each `BUCK` file: `load`, `NAME = VALUE` and the macros' keyword calls, where a
   value is a string, a list, `glob([...])`, a bound name, or values joined by `+`. `c_library`, `c_binary`, `c_test` and
   `c_fuzz` are measured, as in a grade: a `c_test` or `c_fuzz` against the test table of [structure.md](structure.md),
   every other target (a fixture library under `tests/` too) against the product's. `c_embed` writes its header and source with the
   gate's `bin2c`, as `rules/embed.bzl` does, and its source is measured as its target's unit (`rules/c.bzl`),
   so a declaration of its header has its definition (`declaration-type-mismatch`); so too in a package outside the run that a measured target depends on,
   transitively (that package is read for its `c_embed` and deps only, and only its `c_embed` targets are measured). A `c_shared` is not linked here: its `NAME_bytes` is made
   the same way from a stand-in, so what reads its header scans, and its `deps` are measured as the `c_library` targets they are. Any other macro, or a form
   outside these, in a measured package stops the tool.
2. **Units.** Each `.c` source is scanned by `rigor-scan structure_scan unit` with the release compile of `rules/c.bzl`: its
   sealed lists and `_RELEASE_COMPILE`, read from that file, without `-Werror` (warnings are the build's business). The
   product's root, the gate's directory and the generated headers are the include paths. A source that does not scan is
   the finding `unit-not-scanned` with the scanner's last line.
   A source that the tool wrote itself with `bin2c` (a `c_embed`, the `NAME_bytes` of a `c_shared`) is scanned with `RIGOR_SCAN_TYPES`, as
   `rules/structure.bzl` scans it, so the bytes of a table are not read one by one. `tools/debt_targets.sh` marks it where it writes it;
   neither a name, a path nor a text gives a source that mark. A grade also asks for the `linked` facts of such a source alone, this tool for all of them.
   A run with `--work` records what each scan read (`tools/debt_reuse.sh`): the product's files by their sums, and one sum over the
   scanner, how it is called (`tools/debt_scan.sh`), clang, the flags, the cell and every header outside the product. A run with `--reuse` takes a scan when that one
   sum is equal and every file of the scan is byte for byte the same. It is scanned again when a file that is new or gone has the name of
   one of its files (an `#include` could now find another), when one of its files asks `__has_include` or `__has_embed`,
   when it failed, or when its result holds the path of its tree; and everything is scanned again when a new or gone file has the
   name of a header outside the product.
3. **Targets combined, then judged.** `structure_scan combine` makes the facts of each target, and `rigor judge structure`
   judges them in runs of at most `--batch` targets (`tools/debt_batches.awk`). A run never splits a package (one larger
   package is a run alone), and each directory of the second level (`lib/fmt`) starts a new run, so a target added in one
   directory moves no target of another to a new run. These runs report only the rules of one target. The rules across
   targets (`recursion`, `identifier-collision`, `duplicate-definition`, `indirect-cycle-possible`,
   `platform-asserts-missing`, `missing-dep-facts`, `policy-module-without-facts` of `--policy`, and the count rules of
   docs/structure.md, 2c) are judged once more,
   in one run over every target, with each target's facts trimmed to what those rules read: no `declared_types`, and only
   the external `names`, once per target, written into the units (schema 1). Measured on
   a product of 3,392 targets (2.8 GB of facts, 0.2 GB trimmed), that run takes 6 seconds and between 2 and 2.5 GB of
   memory; untrimmed it does not fit in 3 GB.
   The count rules ask what a called function does with the room of a list, and that function can be in a package outside the run.
   `tools/debt_near.sh` therefore scans the sources of the dependencies that hold the functions asked for, and these rules then have
   a judge run of their own, over the facts of the targets and of those sources. It reports only what is in the targets,
   and gets no policy: these rules read none, and a policy is checked against whole modules, of which this run has only some files.
   A caller in a package outside the run is not judged: when a called function starts to count on past the room it got, only a run
   over that caller's package, or over all packages, reports the loop that then reads too far.
4. **Keys.** A finding's key is its rule, module, file, function (or name), and the rest of its fields but `line` and
   `value`, in canonical JSON, with `FILE.c:N` written `FILE.c`. A line that moves keeps its key. The baseline holds each
   key with how many findings had it and the largest `value`. A finding is beyond the baseline when its key is new, comes
   more times, or has a larger `value` (a function that grew).
   A source that does not scan gives only `unit-not-scanned`, and a baseline written then holds that key: runs pass while
   the source does not scan, so its debt can grow unseen, and once it scans all its findings are beyond the baseline.
   Take a baseline only from a run without `unit-not-scanned`.

Output: one line per finding beyond the baseline (all of them without one), `RULE MODULE FILE:LINE NAME DETAIL`, tab
separated, then `count RULE N findings, M beyond the baseline` for each rule. Exit 0: no error beyond the baseline; 1: some;
2: the tool could not run.

## How it differs from a grade
- The include paths are directories, not Buck2's header trees per target, so a header reached by another path in a grade
  is reached here too. Only the release mode is measured.
- A dependency outside the packages, or without C sources, is not named to `combine`, so it gives no `missing-dep-facts`.
- A `c_binary` with a library outside the packages in its closure gives `platform-asserts-missing` only as information (`--info`), with the
  `why` "a dependency is outside the run": that library may be the one that reads `rt/platform.h`. A run over the whole closure decides it.
- Rules that the gate checkout has and the product's grade does not (a gate branch) are reported too; `--without` leaves
  them out, and a baseline written with one gate holds for that gate's rules.

## Tests
`selftest/debt.sh` (in `tools/validate.sh`) runs the tool on `selftest/debt_product` with the programs and the pinned clang
and sysroot of `tools/buck2`: the findings and their counts, a baseline that holds them in a second run (a finding in a
generated header included), a `c_embed` header and generated unit of a package outside the run, a test function within the test table, a
function moved down by three lines (no finding), a function that grew, a new function, a key that comes once more than
the baseline holds, a source that does not scan, a run under `sh`, `--info indirect-untyped-fallback` and `--without`,
`--findings` (every finding, the same output and exit, also when the file cannot be written),
and, judged in runs of one target each (`--batch 1`), a function defined in two packages, found as a
`duplicate-definition` and listed once, the reader of a `c_shared`'s bytes, and a module of `--policy` in another run, which is not
`policy-module-without-facts`. A loop whose list a function without a body fills has the files of a dependency read that call it, and a callback that the policy lists for
another file of that dependency does not stop the judge. A `c_binary` whose library
outside the run includes `rt/platform.h` is no error, also when a measured library stands between them; with the library in the run and no include it is one. With `--reuse`, the output, every finding and the exit are compared with those of a run that scans everything, and the
number of scans taken is counted: over the same product, a changed source, a changed header, a new file that an `#include` finds in the place of
an old one, a changed `c_embed`, a new file with the name of a system header, another cell, and a source that did not scan. A product that calls `rt/conv.h` has only its own cast as a finding. The findings of `--jobs 1`
and `--jobs 8` are the same. `native/tests/debt_generated` checks with a stand-in for the scanner which sources are scanned with
`RIGOR_SCAN_TYPES`, and that `--reuse` takes no scan of a tool that did it the other way.
