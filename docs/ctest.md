# ctest (T003)

Tiny C17 test framework (`ctest/ctest.h`, `ctest/ctest.c`) whose results a test cannot fake.
`c_test` links it automatically (`#include "ctest/ctest.h"`) and defines `<name>_results`.

```c
static void t_add(ctest_t *t) { CHECK_EQ_I64(t, add(2, 3), 5); }
CTEST_SUITE("hello", { "add", t_add })     /* defines main() */
```

Checks: `CHECK`, `CHECK_EQ_I64`, `CHECK_EQ_U64`, `CHECK_EQ_STR` (NUL-terminated, NULL allowed),
`CHECK_EQ_MEM(t, a, alen, b, blen)`. Each executed check is one assertion; a failed check is recorded
(file:line, values) and the test continues. No skip, no expected-failure.

Binary: `<bin> [--seed N] [--out FILE] [--san-log PREFIX --san-report FILE] [--constants FILE]...` (default seed 1, default output stdout;
the two `--san-*` options go together, see "Sanitizer reports"), or `<bin> --replay NAME TOKEN` (see "Property tests"). Exit 0 all passed,
1 some test failed, 2 usage/framework error (bad option, bad or duplicate test name, no tests, I/O error), 3 the farm starved a
test (see "Time limits"; no results are written).
Test and suite names must match `[a-z0-9_]+` (<= 64 chars) and be unique.

### One test per process (`--list`, `--one`)
For a runner outside the binary that starts each test itself, so that each can run in a sandbox of its own.
The whole-binary mode above is unchanged.
- `<bin> --list [--seed N]` prints the suite on the first line, then one test name per line, in the order a whole run with
  that seed runs them (default seed 1). Exit 0; 2 with nothing on stdout for bad options or an invalid suite.
- `<bin> --one NAME --report PATH --nonce N [--san-log PREFIX]` (options in any order, each once; `N` decimal) runs that one
  test in this process, with no fork. It ignores SIGXFSZ, sets the limits a test process has in a whole run (RLIMIT_FSIZE 64
  MiB, RLIMIT_NOFILE 256, RLIMIT_CORE 0, RLIMIT_CPU 20 s; see "Resource limits"), scrubs its stack and runs the test. When the
  test returns it writes the report to `PATH` (created, so it must not
  exist; mode 0600) and calls `exit(0)`, so the leak sanitizer still runs; a test that leaves no descriptor free cannot write
  it. `--san-log` is the prefix `CHECK_TRAPS` reads. The caller names the private `$TMPDIR` `ctest.XXXXXX`, as a whole run does.
  Any setup failure (bad options, unknown test, a limit, the report) is `_exit(4)`, as in a whole run's child.
- The report is 284 bytes, little-endian, no padding: `u32` magic `0x43544531`, `u64` nonce, `u64` asserts, `u64` failed
  checks, then the first failure's message in 256 bytes, NUL-padded. A test that exits or dies writes none.
- The caller does the rest of what a whole run does: its own process group, stdin `/dev/null`, stdout to stderr, a private
  `$TMPDIR` and its quota, the time limits, killing the tree, judging the exit status and the report, the sanitizer logs, and
  the results.

## `CHECK_TRAPS(t, expression)` (T128)
Asserts that `expression` stops the process by the trap of `rigor_require` (docs/require.md): `expression` runs in a child
process (a fork of the test process, same process group) and the check passes only if that child **dies by SIGILL**, the
signal of `__builtin_trap()`. It counts as one check. It fails, with a reason that names what happened instead, when

- the expression returns ("the expression returned, it did not trap"),
- the child exits by itself ("the expression exited with status N, it did not trap"),
- it dies by another signal ("the expression died by signal 11 (Segmentation fault), not by the trap"),
- it makes a sanitizer report ("the expression made a sanitizer report instead: <summary>"; the child's log file is taken,
  so the report does not also fail the test twice), or
- it does not die within 3 s ("timeout after 3000 ms, the expression did not trap"; the child is SIGKILLed).

The reason is the first failure of the test: `CHECK_TRAPS(<expression>): <what happened>`. The child gets SIGILL back at its
default action (in `san` the sanitizer runtime would otherwise turn the trap into an exit), keeps the test's resource
limits (`RLIMIT_CORE` is 0, so no core file is left) and runs inside the test's 10 s. The expression is evaluated only in
the child: its side effects never reach the test. A trap **outside** `CHECK_TRAPS` is what it was: the test died by a
signal and fails.

```c
static void t_traps(ctest_t *t) { CHECK_TRAPS(t, table_get(TABLE_CAP)); }   /* one check */
```
Implementation: `ctest/traps.c` (fork, wait with a deadline, judge the status); `ctest_check_traps` in `ctest.c` records
the check. Selftest: `selftest/require.sh`.

## `ctest_raw(bytes, size)`: memory as bytes
MemorySanitizer reports a comparison of a byte that nobody wrote. A test that compares a whole record with the gaps between its fields, or that looks for
a key in memory that should be empty, does so on purpose: it calls `ctest_raw` for these bytes first, and from there on they count as written. So it
belongs right before the comparison, on the bytes compared and nothing more: a read of a field that the product forgot is not reported
behind it. The `symbols` stage lists every unit that calls it as the info `raw-bytes-test`. In every other mode it does nothing.

## Property tests (#859)
A test can hold one **property**: a body that draws its input from the harness and runs for a fixed number of cases.

```c
#include "ctest/ctest.h"
#include "ctest/property.h"

static void pages_body(ctest_t *t, ctest_draw_t *draw) {
    uint64_t rows = ctest_draw_below(draw, 1000);
    uint64_t per_page = 1 + ctest_draw_below(draw, 50);
    CHECK_EQ_U64(t, pages_for(rows, per_page), (rows + per_page - 1) / per_page);
}
static void t_pages(ctest_t *t) { CHECK_PROPERTY(t, pages_body); }
CTEST_SUITE("report", { "pages", t_pages })
```

| Call | Gives | Shrinks toward |
|---|---|---|
| `ctest_draw_below(draw, bound)` | a `uint64_t` in 0..bound-1 | 0 |
| `ctest_draw_between(draw, low, high)` | an `int64_t` in low..high, both included | the number of the range nearest to 0 |
| `ctest_draw_bytes(draw, buffer, capacity)` | 0..capacity bytes in `buffer`; returns how many | no bytes, then zero bytes |
| `ctest_reject(draw)` | says that the case is no valid input; the body returns after it | |
| `ctest_property_promise(t, body, file, line)` | runs `body` as a property and also fails when fewer than a quarter of the cases are accepted (used by `PROMISE` in `ctest/promise.h`, [promise.md](promise.md)) | |

**Cases.** First 100 fixed ones for every property, set in `ctest/property.c` and not by a product. The draws of case N come from a fixed seed and N
(splitmix64), so they are the same in every run, build mode and mutant; `--seed` shuffles the order of the tests only. One
number in eight is from the lowest 16 of its range and one in eight from the highest 16. When they pass, more cases follow:

- **All combinations.** When the draws of the fixed cases have at most 65,536 combinations together, all of them run. (A byte of a buffer has
  257: its value or the end.) A body whose later ranges depend on its earlier draws is walked the same way; if more than 65,536
  cases would be needed after all, the walk ends there and the next kind follows.
- **The constants of the module**, when there are more combinations: at most 2,000 cases in which one draw, or two, take a value of `--constants`
  and the others are drawn as in the fixed cases. At most 1,000 with one draw: each value at some draw whose range holds it, then
  each at the draw after it, and so on. Then every pair of two draws and two values if they fit in the 2,000; if not, 750 cases with two draws that follow each other
  (the bytes of a word) and two constants, the pairs of the first ones of the list first (about 27 constants for two draws), and the rest picked by a fixed seed.
  Only constants that some draw can take are paired, and one property tries at most 524,288 pairs (`MOST_TRIED` in `ctest/property_plan.c`, a count and not a time)
  to find these 750; when they are used up, the seed picks the rest of them too. Only the first 64 draws of a case take part.

The file of `--constants` is made by a build action from the module's own text (`mutate_tool constants`, `rules/constants.bzl`), one for each
product module in the test's `deps`: every integer and character constant, `case` label, enumerator and constant expression of its sources and
of the product headers they include, macros expanded, the characters of its strings, then each with the numbers beside it and its negative; those in function
bodies first, at most 4,096 of a module, so a long table can push out what comes after it. A source that only includes headers
adds what its product headers hold, or nothing; a tree that has a declaration outside of every header and does not name the source is refused. Of a file that is, to the last byte, what `c_embed` writes, clang reads a copy under the file's own name, with each byte value once and the
same length of the array; whole, 1 MB of data took 5 GB of memory. The copy counts only when clang's preprocessor says the same of both up to the array, and after that exactly what `c_embed` writes;
otherwise, whatever the header does, the file is read whole. No product code runs to make it, and a file that is not whole ends the run with exit 2.
So the cases depend on the code alone: the same tree gives the same cases. The results of the 100 fixed cases alone are counted (`asserts`, the
share a promise needs), so these counts do not move when a constant of the module does. All cases run one after the other in
one child of the test process, which then ends by `exit(0)`, so the leak sanitizer looks at what they left. They share its memory
and `$TMPDIR`: a body sets up the state it needs itself.

**Verdict.** The checks of the fixed cases are the test's: `asserts` is their sum, with those of the case that failed. The property adds a failed check
(`property: ...`) when

- the body draws nothing in any fixed case, every fixed case is rejected, or those that were not rejected executed no check,
- a case draws more than 1024 numbers (each byte of a buffer is one) or from an empty range (`bound` 0, `low > high`), or
- the test already held a property.

A failed check counts in a rejected case too. A case that dies or exits ends the test the same way, so its reason is the usual
one (`killed by signal 11`, `exited with status 1 before reporting; AddressSanitizer: ...`), and `tests-stub` and mutation
runs sort it as they sort any crash. A case that does not end runs into the test's 10 s (`timeout after 10 s`).

**Shrinking.** Each draw is one 64-bit number in a list of at most 1024. The harness runs the failing case again alone, then edits
the list and runs the body again, each run in a child of its own: it takes out runs of draws, longest first, then lowers single
values (0 to 3 first, then by halving). A run past the end of the list draws 0. An edit is kept when the case fails in the same
way (a failed check, the same signal, or the same exit status) and the draws it made are fewer, or as many and lower. It stops
when nothing helps, after 400 runs, or, for a case that ends by an exit status other than 0, after 6 failing runs: in `san` each of
them looks up the symbols of a sanitizer report. No clock decides anything here.

**Reason.** After the usual reason, which is that of the shrunk case, stands what repeats it:
```
1 of 1 checks failed; first: pkg/t.c:16: CHECK_EQ_U64(...): 0 != 1; property: case 1 of 100, shrunk in 12 runs to 2 draws; replay with --replay pages p1.1.1-e4158246
```
The **token** is `p1`, then `.` and a draw in lowercase hex for each draw in order, then `-` and a checksum (FNV-1a, 32 bits, eight
hex digits, over the test's name, a NUL and the token before the `-`). A byte of `ctest_draw_bytes` is its value plus 1, and 0 ends the
buffer. A number of `ctest_draw_between` counts from the one nearest to 0 up to `high` and then on downward to `low`. The token holds the
draws and not the seed, so it means the same case after the generator changes. What a property adds is under 512 characters,
so a reason stays within the 1024 the judges read; a token that does not fit is left out, and the reason says so and names the seed and the case.

A case of the other two kinds is named `case N of all combinations of its draws` or `case N of those with constants of the module`; its token
repeats it without the file.

Other endings: `case N of 100 (seed 1) fails only after the cases before it` (it does not fail alone, so nothing is shrunk);
`at the end of the process, after its N cases (seed 1)` (a leak; no single case); `case N of 100 did not end` with that case's token, not shrunk;
`no single case took most of that time` (the cases together used the 10 s up); and `case N of 100 failed (...) and shrinking it did not end`, with the token of the case as it
was first found, when the time ran out later. A test over its scratch quota names no case: when the quota is read depends on load.

**Replay.** `<bin> --replay NAME TOKEN` runs that one test with that one case, not shrunk, and writes its results to stdout: exit 1
when it fails, 0 when it passes. A token that was changed or is another test's, an unknown test, and a test that ran no property are
usage errors: exit 2, nothing on stdout. The token is also written to stderr when it is found; with `--one` that is the only place,
since its report has no room for it, and a timeout there has none.

**Cost.** A property of 100 cases that pass adds one process to the test and, besides 100 times the body, about 60,000
user instructions (16.19 million against 16.13 million for a binary with one plain test, release, counted with `perf stat -e
instructions:u`); one that fails and is shrunk in 12 runs adds about 25,000 more, and a process per run. The kernel's
instructions for these processes are not in these counts. The cases after the fixed ones cost what the body costs, each: for the body above,
all 50,000 combinations add 17.5 million, and with 100,000 rows the 2,000 cases with constants add 1.3 million (about 350 to 700 a case, draws
and check included). A long list that hardly any draw can take costs more (reading it, choosing the cases and running them): 14 million with 32 draws of `below(4)` and
a list of 4,096, 38 million with 64 draws of `below(2)` and two such lists, and under 80 million when all 524,288 pairs are tried. The list of a module costs one run of clang's parser. All combinations of a slow body can use up the 10 s: the
reason then says that they were being run; draw from a wider range, or make the body cheaper.

**What it does not show.** Inputs outside the drawn ones; with more than 65,536 combinations these are most of them. How many cases a body rejected, as long as one was not. The shrunk case is
small, not guaranteed to be the smallest. A state one case leaves can hide the failure of a later one. A body that takes
long per run can use up the 10 s while it is shrunk: the test then fails as a timeout, with the token of the first failure.

Implementation: `ctest/property.c` (runs and judges cases), `property_draws.c`, `property_plan.c` (the cases after the fixed ones), `property_shrink.c`,
`property_token.c`, `native/mutate/constants.c` (the list). Selftest:
`selftest/ctest.sh`, packages `property` and `property_san`.

## Why a test cannot look green by cheating
Every test runs in a forked child (own process group, stdout redirected to stderr). The test function
returns into framework code that writes one fixed-size report (magic, per-run random nonce, assert count,
failed count, first failure) into an anonymous shared page, then `exit(0)`s. The parent says `pass` only if: the report is
written last (magic set), carries the nonce, `failed == 0`, `asserts >= 1`, and the child exited 0.
Everything else is `fail` with a reason: `exit()`/`_exit()` before returning ("exited without reporting"),
non-zero exit before or after reporting (this is how ASan/LSan/UBSan failures surface), death by signal,
zero checks ("no checks executed"), invalid report, and a fixed **10 s of own time** ("timeout after 10 s";
the process group is SIGKILLed; see "Time limits"). Order is shuffled by `--seed` (splitmix64 Fisher-Yates).

No file descriptor owned by the parent reaches a test: there is no pipe (the report is shared memory) and
the results file is **not opened until every child has finished**; the lines are kept in a fixed 1 MiB
buffer (overflow is a framework error, exit 2) and written once with `O_CLOEXEC`. A test that
`write`/`pwrite`s into every fd 0..255 cannot alter the results (selftest case `fds`).
The actions pass their scripts to the shell as text (`/bin/sh -c TEXT NAME ARGS...`), so no product process can reach them: neither the
runner nor the action's shell holds a file of the action open while a test runs (#542; selftest case `fds/ancestors`, and `selftest/files.sh`
for every rule).

## Output (JSON Lines, one object per test in run order, then the summary)
```
{"id":"<suite>/<name>","status":"pass"|"fail","asserts":N,"reason":""}
{"summary":{"total":N,"passed":M}}
```
`reason` is empty exactly when `status` is `pass`. Strings are JSON-escaped; bytes < 0x20 and >= 0x7f
become `\u00XX`. This is the format the gates `tests-*` parse.

## Sanitizer reports
With `--san-log PREFIX` the parent expects sanitizer logs in `PREFIX.<pid>` (the sanitizers' `log_path`). After each
child ends it reads that child's file, deletes it, normalizes it (`==<pid>==` becomes `==`, the number after `pid=`, `tid=`,
`thread T` and `Thread T` becomes `N`, every `0x<hex>` becomes `0x_`, shadow-byte rows and `(BuildId: ...)` are dropped)
and then:
- appends `; <kind> at <file>:<line> <function>` to the test's `reason`, where `<function>` is the first symbolized
  frame in the product's own code (a relative path that is not ctest itself; runtime and libc frames are skipped).
  `<kind>` is `AddressSanitizer: <error>`, `UBSan: <runtime error text>`, `LeakSanitizer: detected memory leaks`;
  if no product frame exists it is `<kind>; no frame in product code`. The reason stays under 512 bytes (cut);
- appends the whole normalized log under `== <suite>/<name> ==` to the file given by `--san-report`
  (always written, empty when nothing failed with a report; cut at 1 MiB with a marker).

Examples (`san` mode):
```
exited with status 1 before reporting; AddressSanitizer: heap-buffer-overflow at pkg/t.c:16 t_heap_overflow
exited with status 1 after reporting; LeakSanitizer: detected memory leaks at pkg/t.c:29 t_leak
exited with status 1 before reporting; UBSan: signed integer overflow: 2147483647 + 1 cannot be represented in type 'int' at pkg/t.c:34 t_ub_overflow
```
A log can only add text to a failing test or **turn a pass into a fail** ("sanitizer report in a test that looked
passing"); nothing in it can make a test pass. A missing or forged log changes at most the `reason` of a test that
already fails. In `san`, SIGSEGV/SIGABRT/SIGILL/SIGBUS/SIGFPE are handled by ASan (`handle_*=1`), which prints the
stack and exits with status 1, so such a death reads `exited with status 1 ...; AddressSanitizer: SEGV at ...`
rather than `killed by signal N`. In `release` there is no sanitizer, so a signal death stays `killed by signal N`.

## Time limits (#563)
A test has 10 s of **own time**: the wall time since its fork, less the time it waited for a CPU. Linux keeps that wait per
thread (`run_delay`, the second field of `/proc/<pid>/task/<tid>/schedstat`); every 20 ms the runner takes the longest
wait of the test's threads, and every second (and before it calls a test out of time) it also reads every process the test
started: their longest wait and the processor time they used. Own time is never less than **half that processor time**:
a test whose processes keep each other waiting, such as a parent that waits beside its busy children on one CPU, has a
long wait in every process, and only their processor time shows that it is busy. So a test that keeps k CPUs busy uses its
own time k/2 times as fast as the clock, on an idle worker too: one or two busy threads have the full 10 s, four use them
up in about 5 s of wall time. A test that a loaded worker keeps
waiting does not use its time up; a test that computes, sleeps, blocks or deadlocks does, on every run, and its "timeout
after 10 s" (or "timeout: its own processes used N s of CPU while it waited for one", when half their processor time is
what reached 10 s) is a cached failure like any other. `RLIMIT_CPU` (20 s per test process, below) bounds the processor
time of each process.

The binary's tests have **900 s of own time together**: the sum of the own time of its tests. The test that uses it up fails ("timeout: the binary's tests used 900 s of own time together"), the tests after it
fail without running ("not run: ..."), and the results of the tests before it are kept: a slow suite is the product's
failure, cached like any other.

**In `msan` the limits on time of a test and of a binary are twelve times as long** (120 s of own time for a test, 10,800 s for the binary, the farm bounds and the two `RLIMIT_CPU` alike; the 3 s of `CHECK_TRAPS` stay):
MemorySanitizer with origins runs the same test many times slower, so the limits of release stopped hundreds of tests that were not at fault. A test
that never ends still fails there, and in release and san it fails after 10 s. `rigor grade` stops a build that
shows no progress for 900 s, so about eight tests of one binary that hang in `msan` end it without a finding.

**The processes of a test** are every process it starts, whatever group or session they move to: the runner is their
subreaper (`PR_SET_CHILD_SUBREAPER`), so a process whose parent ends stays under the runner, which reaps it and keeps its
processor time. After each test the runner kills every process left under it. It finds them at any depth below it with one
walk of `/proc` per read, which keeps up to 65536 processes; on a host with more, it reads each process's parents one by
one instead, which is slower and gives the same result.

Two **farm bounds** in wall time end a run the farm, not the product, is to blame for: 120 s for one test, and 1800 s for
the whole binary while its tests are still within their 900 s. At one of them the runner sums the processor time of the
test's processes (live ones, the children they reaped, and those the runner reaped):
- 20 s or more: the test kept itself waiting, for example with busy processes forked onto one CPU, and it fails as its own
  ("timeout: its own processes used N s of CPU while it waited for one"); the floor of its own time above normally ends
  such a test long before;
- less: the farm starved it. The runner writes no results, prints
  `ctest: farm: SUITE/TEST waited N s for a CPU in M s of wall time; ...` and exits 3, so the build keeps nothing of the run.

On a worker that does not report the wait (no `schedstat`), the runner cannot tell waiting from working: any test that
reaches 10 s there, and a binary that reaches 900 s, is the farm's (exit 3).

Not covered: time blocked on I/O counts as the test's own, so heavy disk use on a contended disk still depends on load;
processor time itself grows a little on a loaded worker, so a test close to the 20 s `RLIMIT_CPU` can come out either way;
the 3 s of `CHECK_TRAPS` (above) is still wall time.

`selftest/ctest.sh` shows the own time of a test and of a binary, both farm bounds and the processor time of a test's processes without
waiting for them: a copy of ctest reads its clock, the times in `/proc` and the processor time of a reaped process from
`selftest/ctest_time/given.c`, one processor in given numbers that the busy processes share evenly. The processes, their parents, groups
and sessions are real, but they block instead of using the processor; the limits, the walk of `/proc` and the killing are those of ctest.
So each scenario ends at a value of that clock that the load of the machine cannot change (for `orphans` within a given second).
`selftest/ctest_time/kernel.c` shows the rest on real processes that share one processor: once they block, `ctest/waits.c` must say what
their files in `/proc` say, and processes that run, inside the session of the runner and out of it, must be counted, with a value between
two reads of those files, and ended.

Not shown by it: a worker without `schedstat`, the twelvefold limits of `msan`, and `RLIMIT_CPU`.

The tests that hang (`hangs.c`, `property_hangs.c`) run on the same copy, as plain binaries and not through `c_test`: that rule always links
the real ctest, and it has no way to take another one. Such an attribute would let a product link a ctest that lets its tests pass. So no
selftest shows a test that hangs inside a `<name>_results` action; the rule does nothing for such a test that it does not do for any other
that fails. `clock.c` shows that the clock of the real ctest counts the milliseconds of `CLOCK_MONOTONIC`, read between two reads of it.

## `<name>_results` (rules/ctest.bzl)
A build action on RE: `<bin> --seed 1 --out results.jsonl`. It succeeds when the binary ran (exit 0 or 1)
and wrote a non-empty file, so failures are in the file; it fails on exit 2, a signal, or no file. On exit 3 (the farm
starved a test) it fails with exit 75 and the runner's `ctest: farm: ...` line: a failed action is not cached, and the grade
reads exit 75 of `ctest_results` as the farm's failure (retried once, then exit 2; docs/validation.md), never as the product's.
Built in `release` and `san` (incompatible in `cov`/`fuzz`). A verdict is cached until an input changes.
The action also declares the pinned `llvm-symbolizer` as an input and sets (identical in every mode, ignored when
there is no sanitizer): `ASAN_SYMBOLIZER_PATH` and `LLVM_SYMBOLIZER_PATH` to it, and, with `$common` =
`symbolize=1:fast_unwind_on_malloc=0:strip_path_prefix=<exec root>/:log_path=<out dir>/sanlog`,
`ASAN_OPTIONS=$common:halt_on_error=1:abort_on_error=0:detect_leaks=1:handle_abort=1:handle_sigill=1:handle_sigbus=1:handle_sigfpe=1`,
`UBSAN_OPTIONS=$common:halt_on_error=1:abort_on_error=0:print_stacktrace=1:exitcode=1`, `LSAN_OPTIONS=$common:...`.
The compile flags (`-fno-sanitize-recover=all`) and these options keep every sanitizer failure fatal; none is weakened.
Every check the gate relies on is also named, at the value the pinned runtime defaults to (#583): for ASan
`detect_stack_use_after_return=1`, `detect_stack_use_after_scope=1`, `detect_odr_violation=2`, the heap, string and
container checks and `exitcode=1`; for LSan the roots it scans (globals, stacks, registers, TLS), but not its own `exitcode`
(23 by default): LSan runs inside ASan here and its leak exit is ASan's `exitcode=1`, the `status 1` above; for MSan and TSan
(`docs/toolchain.md`) what they poison and report (`_ASAN_KEPT`, `_LSAN_KEPT`, `_MSAN_KEPT`, `_TSAN_KEPT` in
`rules/ctest.bzl`). A runtime reads its environment after a binary's own `__asan_default_options` (and the like), so
these values win over any such hook; a product that defines one is the `symbols` error `sanitizer-hook-defined`
(`docs/product-checks.md`).

### `real_stack = True` (#583)
A test that reads the stack a call left behind (a check that a secret was wiped) declares `c_test(..., real_stack =
True)`. Three things change, and nothing else:
- in `release`, the test's own `srcs` are compiled with `-ftrivial-auto-var-init=uninitialized` instead of the hardened
  profile's `zero`, so its probe sees what the call left there. Its deps and the product are compiled as always;
- in `san`, the test runs with `detect_stack_use_after_return=0`, so its frames are on the real stack and not on
  AddressSanitizer's fake stack;
- it has no msan results target: MemorySanitizer reports every read of stack the test did not write. The `tests-msan`
  verdict lists it in `metadata.real_stack` with these settings and `msan: skipped (real_stack)`, and reports it as the
  info `real-stack-test` (fields `target`, the test, and `module`, its package). A package with a `real_stack`
  test and no test that msan runs (every other one is `real_stack` or `msan-not-applicable`) is the error `real-stack-only`
  (field `module`): msan would cover nothing there, so each such package keeps at least one plain test that msan runs.

A threaded `real_stack` test keeps its tsan result. `real_stack` is a parameter of `c_test` only: `c_fuzz`, `c_sim`,
`c_library` and the rest refuse it as an unknown parameter.
In BUCK files `buckfiles` accepts it on `c_test` as a boolean literal only (`bad-argument` why `value` otherwise), like
`threads`.
The second output is `san_report.txt`, available as the sub-target `<name>_results[san_report]` (and materialized
beside `results.jsonl`). It holds no PIDs, addresses or worker paths, so two cold runs are byte-identical.

## `c_fuzz` runs (rules/fuzz.bzl and rules/fuzz_rule.bzl, `fuzz_run`)
The same symbolizer and fatal options (one shared helper, `sanitizer_env_lines` of rules/ctest.bzl) apply to the fuzz action, minus
`log_path` (the report stays on stderr and is filtered). Outputs `report.txt` (`<name>[report]`) and `crash`
(`<name>[crash]`) are declared; see `docs/toolchain.md`, "Fuzz runs".

## Resource limits (T097)
A mutant of a write retry once made a real-directory test write the same bytes forever and filled the RE worker's CAS
temp disk, which broke every lane's builds for hours. Tests may write small real files under `$TMPDIR`, so the
harness bounds what any one test can consume. The limits are set in `ctest_run` (`ctest/ctest.c`) before any test runs, the
same in release, san, cov and every mutant run (a mutant run is the same binary), and `ctest/perf.c` sets the same:

| Limit | Value | Effect |
|---|---|---|
| `RLIMIT_FSIZE` | 64 MiB per file | a write past it fails with `EFBIG` (`SIGXFSZ` is ignored), so the test's own check fails |
| `RLIMIT_CPU` | 20 s per test process (the runner itself: 600 s) | an infinite loop dies by `SIGXCPU` (`killed by signal 24`); twice the 10 s of own time, so two busy threads still pass |
| `RLIMIT_NOFILE` | 256 | a leaking loop of opens fails with `EMFILE` |
| `RLIMIT_CORE` | 0 | no core file |
| scratch quota | 256 MiB (apparent size) and 4096 entries per test | many files, each under 64 MiB, cannot add up |

The scratch quota: the runner makes a private directory `$TMPDIR/ctest.XXXXXX` (`/tmp` if `$TMPDIR` is unset) for each test and
sets `$TMPDIR` to it in the test process; while it waits it measures the directory every 20 ms (`nftw`), kills the test's process
group when it is over the quota (result `fail`, reason `scratch quota exceeded (limit 256 MiB, 4096 entries under $TMPDIR)`), and always
removes the directory afterwards, so a test also starts with an empty `$TMPDIR` and leaves nothing behind. A test that writes
elsewhere (a hard-coded path) is bounded by `RLIMIT_FSIZE` alone. The overshoot is what the disk writes in 20 ms.
A test killed by a limit is a failed test, so a mutant that hits one is `killed-assert` (the check failed) or `killed-crash` (signal or quota), never `unrun`
or an action error. Selftest: `selftest/ctest.sh` package `limits` (write-forever, many files, many entries, descriptors, the limits
themselves) in release and san; `selftest/mutate.sh` module `runaway` (the `left -= w` -> `left += w` mutant).

## Known limits
- A hostile test can still run arbitrary code in its child; the nonce only stops accidental or naive
  forgery of the report, not an attacker who reads the process image. The suppression scan and review
  cover that.
- Tests are isolated by `fork`, so order dependence can only go through the file system or environment;
  `--seed` still catches that.
- The 10 s limit is wall-clock and fixed in `ctest.c`.
