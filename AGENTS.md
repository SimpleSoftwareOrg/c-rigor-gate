# Rules for coding agents (c-rigor-gate and every product graded by it)

These rules are mandatory. If a task conflicts with them, stop and report; do not work around them.

## Roles
- **Owner:** Mihail. Decides scope, holds the signing key for loosening any gate.
- **Orchestrator:** a Claude Opus session. Writes task contracts (`plan/tasks/T<NNN>-*.md`), checks acceptance (rule 8),
  reviews gate code line by line, merges and pushes. Writes no product code.
- **Contributors:** coding agents, one task at a time, each in its own git worktree on branch `check/<N>-<slug>` for issue N.

## Hard rules for contributors
1. **Stay inside your contract.** Touch only the paths your task lists. A diff outside them is rejected whole.
2. **Never weaken a check.** Do not edit flags, thresholds, baselines, canaries, tripwires, expected-test lists,
   or tests you were not asked to write. Do not add `#pragma ... diagnostic`, `NOLINT`, `-Wno-*`,
   `__attribute__((no_sanitize))`, skips, retries or sleeps. If a check is wrong, say so in your report.
3. **Never special-case the grader.** No code that detects tests, fixtures, CI, the gate or file names to change
   behaviour. No hard-coded expected outputs.
4. **Stay out of what is not yours.** Do not read or list other worktrees, other agents' files, keys, the configuration
   of the machine, or any `*-hidden` repository. No network, except Buck2 fetching URLs pinned by sha256 that your task names,
   and pushing your own branch and opening its pull request with `gh`. Never push, merge or rebase `main`, and never push
   to another agent's branch.
5. **Build only with Buck2** through `tools/buck2`. The gate is C, POSIX shell or bash, `jq` and Starlark: **no Python**, and no
   other interpreter. `selftest/files.sh` fails for it. Nothing gets installed. Missing tool: ask in your report.
6. **The filesystem:** write in your worktree and in the scratch directory your task names. Set `TMPDIR` to that directory.
7. **The farm is shared.** Do not loop builds.
8. **Your report is not evidence.** The orchestrator takes each result from a run that you did not report: a green run of
   the required checks on GitHub at exactly the commit in question counts, and nothing has to run again on a machine of
   ours. What GitHub does not run, the orchestrator runs again: the checks that docs/validation.md names, and any
   acceptance command of the task that no hosted job ran. When a change touches the checks themselves, such as workflows,
   self-tests, `tools/validate.sh`, canaries, tripwires or the list of required checks, a green run alone is not enough:
   another agent reads the change first. Report exactly what you
   ran and its real output, every deviation, and anything you could not do. Saying "done" for something
   not done is the worst possible outcome; an honest "blocked" is fine.
9. **Commit** to your own branch with clear messages. Never amend or force-push someone else's commits.
10. **No deploy waits for a time.** A deploy, a release or a merge follows an event: a finished and green change, a report of a user, a metric. Never
   the clock: no quiet hours, no window, no closed days, no scheduled deploy, no hold until a date. Do not propose such a wait, and do not build or
   keep code, workflows or settings for it. What may refuse a deploy or take it back is what is seen of it: a red check, the rehearsal, health, the watch.

## Working efficiently
1. Run a long command in the background, with its output in a file, and wait for it once. No sleep loops and no polling.
2. Never `buck2 kill` unless a check needs a cold daemon, or you are done with a tree. A selftest you change must pass twice in a row.
3. Run exploratory scripts under `timeout 300`. If you are 45 minutes in without a passing acceptance step, report
   progress and the blocker instead of continuing silently.
4. Read files by line range and filter the output of commands. Make small edits instead of rewriting whole files.
5. Do not merge `main` into your branch unless the task says so or a real conflict blocks you.

## C rules (products)
- C17, compiled only through the `gate//rules` macros. No raw `cxx_*` rules, no `compiler_flags`.
- Static memory or arenas handed in by the caller; no `malloc` outside the `core` arena module.
- Clock, randomness, environment, filesystem and network are injected ports. Pure core, thin adapters.
- Small functions and files, by the limit table of `docs/structure.md` (a body of at most 20 lines and 20 statements, 4 parameters, nesting 3, cyclomatic 10, files of 500 lines, lines of 160 characters), no recursion, no VLAs, every return value checked.
- Tests go through the module's public header only. No `static` -> non-static just for tests.
