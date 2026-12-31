# Test Time Checker (`tools/testtime.sh`)

Checks JavaScript, Python and shell test files for real-clock reads (`test-real-clock`) and fixed waits (`test-sleep`).

```sh
tools/testtime.sh [--base REV] [ROOT]
```
Scans tracked and non-ignored untracked files under `ROOT` (default `.`) inside `tests/`, `test/` or `selftest/`, or named `*_test.*`, `*-test.*`, `test_*.*`, `*.test.*` or `*.spec.*`. Files without an extension are matched by their `#!` line.

## What It Looks For

The rules live in [tools/testtime.tsv](../tools/testtime.tsv) (`LANGUAGES`, `KIND`, `PATTERN`, `ADVICE`), run from top to bottom on each line after stripping comments (in JS `//`, and a block `/* */` that begins its line; `#` in Python and shell). Every remaining match of a `test-real-clock` or `test-sleep` row is one finding.

- `test-real-clock`: real clocks (`performance.now`, `Date.now`, `new Date()`/`Date()`, `hrtime`, `timeOrigin`, `process.uptime`, `Temporal.Now`; `time.time`/`monotonic`/`perf_counter`/`process_time`/`thread_time` with `_ns`, `gmtime()`/`localtime()`/`ctime()`, `os.times()`, `datetime.now`/`utcnow`/`today`, `from time import`, `import time/datetime as`; shell `SECONDS`, `EPOCHREALTIME`, `EPOCHSECONDS`, `date` without fixed `-d`/`-r`, `printf '%(...)T'`).
- `test-sleep`: fixed waits (`setTimeout`, `setInterval`, `waitForTimeout`, `timers/promises`, `Atomics.wait`, `scheduler.wait`; `time.sleep`, `asyncio.sleep`, `from asyncio import sleep`; shell `sleep`, `read -t`).

## What Is Free
Each `free` row in [tools/testtime.tsv](../tools/testtime.tsv) removes safe code before the rules run:

- Fakes and test clocks: `window.`/`globalThis.`/`global.`/`self.` prefixes, property or object assignments (`timeOrigin: 0`, `fake.setTimeout`), fake methods (`setTimeout() {}`, `Date () {}`), `function Date()`, a timer's name as a text (`name === 'setTimeout'`; a call through the name in brackets and a call inside a text still count), and `const saved = Date.now;` (kept to restore later).
- No-op yields and fixed dates: `time.sleep(0)`, `asyncio.sleep(0.0)`, `from datetime import time as ...`, `date -d '2026-01-01'`, `date -r file`, and list forms `['date', '-d', '2026-01-01']` / `['date', '-r', 'file']`.
- Limits held by another program (`timeout 30 cmd`, `timeout=30`, `{ timeout: 5000 }`) and event waits.

## How to Take a Place Away

- A time of the test: pass a clock or timestamp in, or use `new Date(5)` / `date -d '2026-01-01'`.
- A count: assert steps, messages or loop tries instead of elapsed time.
- An event: wait on a promise, pipe, lock, exit or state change instead of sleeping.
- Polling until something holds (never a duration): use one helper per language and allow that one file in the list:

```js
async function until(ask, limit) { for (let i = 0; i < limit; i++) { if (await ask()) return true; await new Promise((done) => setTimeout(done, 50)); } return false; }
```
```python
import time
def wait_until(ask, limit):
    for _ in range(limit):
        if ask(): return True
        time.sleep(0.05)
    return False
```
```sh
wait_until() { max=${1:?need limit}; shift; tries=0; while [ "$tries" -lt "$max" ]; do "$@" && return 0; tries=$((tries + 1)); sleep 0.05; done; return 1; }
```

## Allow List (`tools/testtime/allowed.tsv`)

Tab-separated `FILE`, `RULE`, `COUNT`, `REASON` (`#` lines allowed; CRLF stripped). Only for the polling helper and tests of real clocks or real waiting.

- Count above list, count below list (`Lower the count`), missing file or non-test file: exit `1`.
- Missing reason, count `0`, or duplicate entry: exit `2`.
- `--base REV` (before `ROOT`; the caller names a commit of the main branch) rejects added lines and grown counts (exit `1`), including inside a subdirectory `ROOT`; shrinking is fine.
- Exit `0` clean, `1` findings, `2` cannot judge (no git, no files, unreadable file, bad revision, tab/newline in name, line over 200,000 bytes, missing or empty table, or unfinished judge).

## Not Seen

- Saving and later calling a clock (`const saved = Date.now; saved();`), aliases (`const p = performance; p.now();`, `t = time; t.monotonic()`, `cmd=sleep; $cmd 1`, `alias s=sleep`), destructuring (`const { now } = Date`), bracket lookup (`Date['now']()`, or a timer's name with spaces inside the brackets), `getattr`, `importlib`, `__import__`, `Reflect.construct`, `Intl.DateTimeFormat`.
- Calls split across lines (`process\n.uptime()`, `new\nDate()`, `time\n.sleep(1)`), `new Date\n(5)`, Allman fake methods (`setTimeout()\n{`), `date -d '2026-01-01' -d 'now'`, `s\leep 1`, `python3 -c` / `node -e` / `awk systime()` inside shell, and comment lines inside multiline strings or heredocs.
- Files under other names: `__tests__/`, `*.ts`, a program without an extension outside the three folders, a program whose name has another dot (`tests/v1.0_run`), upper-case endings, a `#!` line over 80 bytes, a link that leads nowhere.
- A real timer called through its module (`timers.setTimeout(cb, 50)`): it looks like the timer of a fake.
- Submodules (gitlinks), directory symlinks, `Event().wait` and `select.select` timeouts. Plain messages that contain banned words can be worded otherwise.
