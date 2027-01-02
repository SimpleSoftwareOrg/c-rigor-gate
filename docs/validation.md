# Validating a branch

1. On your machine run only the quick checks: `selftest/files.sh` and `selftest/hosted_test` (neither builds anything), and the red and the green
   program of your change, or the one selftest it is about (`tools/validate.sh --only NAME BRANCH`).
2. Push the branch and open a **draft** pull request to `main`. It starts every required check on GitHub's runners, on the commit that GitHub
   makes of the branch and `main`. A pull request to another branch starts none of them.
3. Whoever decides on the change reads those runs, not the author's words. The label `ci:green` is there only when the jobs of native, files and
   selftests passed on the head (`tools/ci-green`). It does not cover `hello` and `protected paths`, which a merge needs too: look at those two.

Every required check still has to pass before a merge. The merge queue asks for all five again, but native and selftests skip their jobs there when a
run of the pull request passed this very tree on the same runner image; `files green`, `hello` and `protected paths` always run. Only the place
changed: a whole run of
`tools/validate.sh` on your own machine is not asked for. What GitHub cannot run is listed below (`perf`, three canaries, the heavy tier). When a
change touches what `perf` or those canaries test, say so in the pull request: the orchestrator runs them before the merge (`AGENTS.md`, rule 8).

## `tools/validate.sh`

```sh
tools/validate.sh [--dry-run] [--full] [--root-lanes 1|2] [--only NAME,...] BRANCH
```
GitHub's jobs call it with `--only`; without that it runs every selftest. It prints one table: selftest, exit code, seconds, last line. Run it in a worktree at the branch, merged with `main`. It never merges, pushes or fetches. Exit 0 only if every selftest exited 0. The logs are `$TMPDIR/validate/<selftest>.log`. `--dry-run` prints the plan and runs
nothing. `--full` says what it does anyway.

Nothing is left out for a small change. A whole run is mostly cache hits, and a map from paths to selftests has to be right to be safe.

| Lane | Selftests |
|---|---|
| root, one after the other, because they share one Buck2 daemon and read `buck2 log what-ran`, which names the last command | `product_checks profiles require ctest promise perf_records perf toolchain android fuzz glibc_only sim sanmodes structure mutate third_party` (`glibc_only --or-skip`: a runner without docker skips it) |
| one lane each, because they build in their own clones or worktrees, or not at all | `files`, `grade`, `promise_grade`, `objection`, `canaries` (`--jobs 32`), `tripwires` (`--jobs 12`), `native_tests` (`--jobs 4` and the revision), `explain_cost` |

With `--root-lanes 2`, the default, the selftests of `second_root` (`toolchain android fuzz sim sanmodes structure mutate`) leave the root lane and run, in the same
order, from a second worktree of the branch at `$TMPDIR/validate/root2`. That is another project root, so another Buck2 daemon and another
`buck2 log what-ran`. The two lists take about the same time on the farm, and together they were the whole wall time of a run (#504). In 41 farm runs the
one root lane was the run's wall to within 10 s (mean about 1,800 s, against 1,137 s for `grade`), so two are the default. `--root-lanes 1` runs
the whole root lane in one daemon, at the cost of that wall. Each lane is a job of its own, so a process group of its own. The worktree and its daemon are removed at the end, and
also when the script gets TERM or INT: it then ends the process group of every lane first (the lane, its selftest and that selftest's children, such as
a Buck2 client), and exits with 143 or 130. `selftest/validate_test` shows this with stand-in selftests (CI runs it).

`--only NAME,...` runs only those selftests, each in its lane as above. `VALIDATE_CANARY_JOBS` and `VALIDATE_TRIPWIRE_JOBS` set how many grades the canaries and the
tripwires run at once (32 and 12 by default), and `VALIDATE_PART` (K) runs part K of the one selftest that `--only` names (`selftest/<name>.sh
--part K`); a selftest in parts says how many in its line `parts=COUNT` (`toolchain`, `sim`, `canaries`), any other refuses it. `.github/workflows/selftests.yml` runs
every selftest that way on GitHub-hosted runners, one job each, a selftest in parts one job per part, and the light selftests in groups (a job named
with `+`, whose selftests share one node, so its cold start is paid once), through `tools/buck2-auto` in mode local, except one: `perf` needs a
hardware instruction counter that the runners lack (so do the three canaries that run the perf gate). So no check of a pull request on GitHub
sees an instruction count: the pinned count of `memmove`, the ratios, the complexity classes and the mutants that only their cost kills are judged on
the farm alone. `perf_records` runs on GitHub and tests the rest of the perf rule: its fixtures build and run, two cold runs decide the same, the
C library's bytes grow as they must, each failure has its status, and a worker without a counter says so ([perf.md](perf.md), "Selftest").
`native_tests` and native.yml run the same tests on other builds: native.yml on
those of the runner's compilers, and
`native_tests` runs `native/tools/test.sh` in full on a release build with the pinned clang, lld and sysroot, still without the trace shims (`CC_BUILD_TRACE=0`,
though they build on glibc 2.31 since #738 and `trace` lists its stat imports since #754). So `trace_test`, `grade_looks`, `judge_looks` and the san build,
are covered only by native.yml. `selftest/hosted_test` fails when a selftest of `tools/validate.sh` is neither in a job of that workflow nor on
its farm-only list (`files` is files.yml's job), when one runs in two jobs or also as a step of another script, when two jobs of the matrix share a concurrency group, and when `tools/ci-green` does not require exactly its jobs; a new selftest goes
in both. On main, each node there starts from the fetched toolchain trees that GitHub's cache keeps (main's toolchain job writes them, main's
other jobs restore them, branches and pull requests fetch as usual, and a restored tree is compared with its manifest before any action sees
it; docs/toolchain.md, "Restored trees").

The required checks are `files green`, `native green`, `selftests green`, `hello` (buck2-auto.yml) and `protected paths` (scope.yml). They run
on GitHub's hosted runners (`ubuntu-24.04`, nothing self-hosted) for each pull request to `main`, on the merge commit that GitHub makes of it
and `main`, and again in the merge queue (`merge_group`), on `main` with the pull requests ahead of it, which is what merges; then once more
for the push to `main`. A newer push to a pull request cancels its older run; no run of `main` or of a merge group is ever cancelled
(`selftest/hosted_test`, rules 8 and 11). `protected paths` fails a pull request that changes `.github/**`, `tools/validate.sh`,
`selftest/**` or a signer file of `gate/` (`human_signers`, `allowed_signers`, and `signer_roles.toml` once it exists), unless it carries the label `protected:ok`, set by
the lead after another agent than its author has read the change: these runs use the pull request's own copy of those files ("Which `tools/validate.sh` runs", below).
The farm is optional: it may speed builds up or run the heavy tier, and no merge waits for it, but for `perf` and its three canaries when the change touches what they test. When native, files or selftests fails on main itself, `.github/workflows/main-red.yml` opens
one issue labelled `main:red`, or adds the run to the open one. It closes the issue, naming the green runs, once each workflow that went
red there is green again on main at a commit that descends from every red commit in the issue; a green selftests run closes no red of
native (`selftest/hosted_test` runs that step against a stand-in `gh`).

A pull request or a merge group that changes only inert paths (the `inert` lines of `native/modules`, `docs/**.md` today;
docs/modules.md) runs no job of native and selftests but `queued`. Its step `changes` lists the paths changed from the base (the pull
request's base commit, the merge group's `base_sha`) to the commit under test, and asks the base's `native/tools/modules owner`, main's
copy and not the branch's, for the owner of each. Only when the answer is `-` for every path, and no path is under `.github/`, do the
jobs skip; `native green` and `selftests green` then pass, and `tools/ci-green` takes such a run as passed. Any doubt runs everything: an
empty diff, a base that cannot be read, a classifier that fails or answers for other paths, a name that git quotes, a push to `main`
(`selftest/hosted_test`, rule 17). `files green`, `hello` and `protected paths` run as always.

`selftest/<name>.sh` can be run alone. A script that is a step of another one:

| Script | Is a step of |
|---|---|
| `selftest/embed.sh` | `ctest` |
| `selftest/shared.sh` | `third_party` |
| `selftest/worker_image.sh` | `product_checks` |
| `selftest/mutants_cache.sh`, `selftest/mutants_lane.sh`, `selftest/canary_cache.sh` | `grade` |

A new selftest goes into one of the two lists of `tools/validate.sh` or is called by a script that is in one. `selftest/files.sh` fails for one that nothing runs.

## `selftest/files.sh`
The one selftest without Buck2 and without the farm: it needs `bash`, `git` and `jq`, takes a few seconds, and runs for every pull request, merge group and push to `main` (`.github/workflows/files.yml`). It checks what nothing else notices:
- there is no Python file, no script with a Python interpreter and no call of Python;
- every file, script and program that a text names exists, and the links of the documents lead somewhere;
- what stands in two places is the same in both: the gate's libraries, the system libraries, the fuzz budgets, the wire constants;
- the worker image is pinned, and the rules read only known keys of the root configuration;
- the recorded inputs have their recorded sums; every tripwire is whole, every gate has a canary that expects it to fail or a reason why not, and every witness directory has its shape.

`selftest/files.txt` lists the exceptions, each with its reason. One that nothing needs any more is an error.

## The C programs: `native/tests`
The C programs have tests of their own, which need neither Buck2 nor the farm. `.github/workflows/native.yml` runs them for every pull request, merge group and push to `main`, with the runner's gcc (release) and clang (ASan, UBSan, LSan):

```sh
native/tools/cc_build.sh release out/release    # or san; the flags read from native/c.bzl, and the pinned clang major when installed
native/tools/style out/release                   # no comments, short functions, ...; native/tools/style_test for its red tests
native/tools/test.sh out/release                 # everything below
native/tools/test.sh out/release --part 2        # one of its four parts (1 to 4); native.yml runs each part of each build as a job
```
`cc_build.sh` reads its compile and link flags from `native/c.bzl` (`cc_build.sh flags release` and `cc_build.sh link release` print them), so the local build and the Buck2 build cannot drift apart. It reads strictly: every line of `SEALED_HEAD`, `_COMPILE_BY_MODE` and `_LINK_BY_MODE` must be one flag or one mode in the form it knows, and `_SAN` one string. A comment, a blank line or a second list joined with `+` makes it refuse to build (exit 2), rather than skip a flag the Buck2 build has. `selftest/files.sh` checks the rest: `_compile_flags` adds nothing to `SEALED_HEAD`, and there are exactly the two modes. `selftest/toolchain.sh` checks what the farm really runs: every C target of `native/` is built by the rules of `native/c.bzl` (#460), so in release and san every compile action of `native/` that `buck2 aquery` shows is a `c_compile_chunk` running `native/compile.sh` and every link a `cxx_link_program` running `native/link.sh`, all with c.bzl's one set of flags. Any other action of `native/` that runs the toolchain or has a category of C, such as the prelude's `cxx_binary` with flags of its own, is red (`selftest/native_c_actions.jq`, #561). It sees an action as C only by its category or by a program of the toolchain in its command, so a rule under `native/` that compiles through a script of its own, naming neither, is a known limit. Without `CC` it builds with the major version of the pinned toolchain's clang (`bin/clang-19` in `toolchains/BUCK`) when that is installed, since another version gives other warnings: clang 19 refuses a file without a final newline under `-Wpedantic`, and clang 22 accepts it. Without it, `cc` builds and the script says so (#559).
It still compiles against the host's headers and C library, not the farm's glibc 2.31 sysroot with `-nostdinc`, so a call that the older glibc lacks passes here and fails on the farm; that is later work in #559.

- The readers, the regular expressions, the Unicode tables and the integers against recorded vectors (`native/tests/*_test.c`, `native/tests/vectors.sums`).
- The recorded cases of the judges, the scanners, the generators and the commands, one stream per file (`native/tests/cases/`, replayed by `native/tests/replay`; [native/tests/cases/README.md](../native/tests/cases/README.md) says how to add or change one), inputs changed at random (`native/tests/changed`), and random C programs with a known answer (`native/tests/scan/shapes`).
- The golden cases of the judges, in a plain and in a hostile environment (`native/tests/oracle/run`), and the paths each judge looks at (`native/tests/oracle/trace`).
- The grade driver with a stand-in for Buck2 (`native/tests/grade_faults`, `grade_runs`, `grade_choices`, `grade_looks`, `lane_faults`) and a judge whose looks at files fail (`native/tests/judge_looks`).
- The replay itself (`native/tests/replay_test`). Its 9 checks of the sandbox of a case run only where bubblewrap can make one; elsewhere they are one skip. The CI job installs bubblewrap and runs `test.sh` with `REPLAY_SANDBOX=bwrap`, so a sandbox that cannot be made fails the job instead of skipping.
- The generator of the glue of an event module, on a module of its own (`native/generate/event_glue_tests/run`, [events.md](events.md)).
- The constants of a library of 24 sources in the memory of one (`native/tests/many_sources`): the syntax tree of a source goes before the next is read.
- Every judge on hostile inputs under a limit of processor time (`native/tests/judge_scale`, inputs made by `native/tests/scale/make`, #426): for each
  input file of each gate a line of 1,000,000 characters, 100,000 entries and 100,000 levels of nesting, and the inputs of #426 (typedef names with
  several spellings each, 20,000 colliding names, 80,000 nested `_Atomic(`, lines of 1,000,000 characters that start many matches, 50,000 approved
  suppressions, 25,000 tests with 25,000 deps on them). Each judgement must end within 5 seconds of the processor with exit 0, 1 or 2.

What was right comes from the gate at `64b6e93`, recorded once; a new or changed case is written by a person. The replay and the random changes are perl, like `prove`, and `selftest/files.txt` names them. The same job runs the red tests of the canary pack (`selftest/canary/test`), of `selftest/tool.sh` (`selftest/tool_test`) and of `gate/rigor` (`selftest/rigor_test`). `native/tests/BUCK` has the vector tests, the recorded cases and the checks over them (`command_real_signer`, `command_same_steps`, `changed`) as Buck2 targets, not the others above or `native/tests/command/explain_rules` ([explain.md](explain.md)), and `tools/validate.sh` runs none of them: the CI job is where they run. Since #450 the targets of the command cases (`cases_command_*`, `command_real_signer`) need bubblewrap: a case with programs of its own in `bin/` finds them as `/usr/local/bin` in a sandbox of its own, so `command_real_signer`, and each `cases_command_*` target with such a case, stops and says why wherever bubblewrap cannot make one, such as inside another sandbox or on a remote worker. `selftest/driver/` has the tests of the grade driver that need the farm, by hand.

### Coverage of the C by these tests
`native/tools/coverage.sh OUT_DIR` builds the programs with clang 19's source coverage (`cc_build.sh release`, unoptimised, the frame
limit off), runs `native/tools/test.sh` on them without the replay sandbox, and writes `OUT_DIR/report.txt` (per file) and
`OUT_DIR/directories.tsv` (per directory). The profile path is built into the programs, so a case that clears the environment still
counts. Expected failures in that run, which come from the instrumentation: two command cases (`approvals` 59, `verdict` 120) cannot
write their profile under their file-size limit, and `native/tests/oracle/trace_test` sees the profile runtime call `atoi`. Measured on
55303333 (#448):

| Directory | Lines covered | Branches covered |
|---|---|---|
| `src/` | 98.8 % of 32,655 | 94.1 % of 18,650 |
| `command/` | 96.3 % of 5,908 | 89.5 % of 3,156 |
| `scan/` | 86.0 % of 9,055 | 80.4 % of 5,610 |
| `grade/` | 94.3 % of 3,776 | 79.6 % of 2,468 |
| `mutate/` | 98.0 % of 3,084 | 93.5 % of 1,958 |
| `generate/` | 99.4 % of 2,527 | 95.9 % of 1,320 |

`native/tools/test.sh` runs every part even when an earlier one failed, so one failing case does not hide the coverage of the rest.

## No Python at run time
`selftest/files.sh` reads text, so it cannot see a call of Python that a rule or a script builds at run time. The image that the actions run in
answers that: it has no Python, so an action that calls Python fails. `selftest/files.sh` is red when a path or a link in `tools/worker-image/files.txt`,
the list of every file of the image, names Python: an interpreter, a library, a folder or a file of it, in any version and folder; and when the
image that `.buckconfig` pins is not the one of `tools/worker-image/image.id`. `.github/workflows/worker-image.yml` builds the image again when a file
of `tools/worker-image` changes, and is red when its Id or its list differs; it is not a required check. Not seen: a call whose failure the script
ignores (it cannot do anything), and an interpreter under another name.

## The seccomp profile of the node
The node of `tools/buck2-auto` runs its containers under `docker`'s default seccomp profile, pinned in this repository (`selftest/no_py_image.seccomp.json`, byte for byte that of the tag `docker-v29.10.1`, checked by its sha256), with one rule added: `personality(2)` and `perf_event_open(2)` with any argument. MSan turns off address randomization with the first, which the default allows only for a few arguments, and without it the msan tests die before their first test; the perf gate counts with the second, which the default allows only with `CAP_PERFMON`, and without it the perf canaries get `perf-counter-unavailable`.

## The farm, optional
The farm validator, when it runs, runs `tools/validate.sh` on a pull request's head merged with the current `main`, and
`tools/validate.sh --full HEAD` once a night on `main` (the commit status `nightly`). It is not a required check, and no merge waits for it.
It is where `perf`, its three canaries and the heavy tier can run, which the hosted runners cannot. When a change touches what `perf` or those canaries test,
the orchestrator runs them before the merge, without waiting for the validator.

A build of this repository runs every action on the farm, but the checks with `sandbox = True` (`native/check.bzl`): their cases need a bwrap sandbox, which the
workers refuse on purpose, so Buck2 runs them on the machine that calls it. Where nothing may run, say so in the configuration of the user
(a file in `~/.buckconfig.d/`, read when a Buck2 daemon starts):

```ini
[script_check]
  local = false
```

Then `//native/...` leaves them out and says how many, naming one of them is an error, and `selftest/toolchain.sh` builds the rest. The hosted jobs run them.

## Which `tools/validate.sh` runs
The hosted runs of a pull request and of the merge queue run the copy of `tools/validate.sh`, of the selftests and of the workflows that
the commit under test holds, so a pull request could change what judges it. That is why `protected paths` (`.github/workflows/scope.yml`)
fails a change to them until it carries `protected:ok`, which the lead sets after another agent than its author has read it. The farm validator instead puts `main`'s `tools/validate.sh` over
the branch's copy (#381), so there a change to this script, or to its lists, judges the pull requests after it merges, not itself.
