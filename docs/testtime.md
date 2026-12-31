# Test Time Checker (`tools/testtime.sh`)

Checks JavaScript, Python and shell test files for real-clock reads (`test-real-clock`) and fixed waits (`test-sleep`) without parsing source code.

```sh
tools/testtime.sh [--list FILE] [--base REV] [ROOT]
```

It scans tracked and non-ignored untracked files under `ROOT` (default `.`) that live under `tests/`, `test/` or `selftest/`, or match `*_test.*`, `*-test.*`, `test_*.*`, `*.test.*` or `*.spec.*`. Files without an extension are checked by their `#!` line.

## How It Works

The checker strips comments line by line (and `/* ... */` block comments and regex literals in JS), then searches everything that remains — including string literals — so code embedded in strings for a page or a shell is checked automatically. When unsure whether text is a comment or a regex, it treats it as code.

- `test-real-clock`:
  - JS: `performance.now(`, `Date.now(`, `new Date()`, `new Date;` (no arguments), bare `Date()`, `hrtime`, `process.uptime(`, `timeOrigin`.
  - Python: `time.time(`, `time.time_ns`, `time.monotonic`, `perf_counter`, `process_time` (with `_ns`), `datetime.now(`, `utcnow(`, `today(`, `import time as ...` / `import datetime as ...`, and `from time import ...` / `from datetime import ... as`.
  - Shell: `SECONDS`, `EPOCHREALTIME`, `EPOCHSECONDS`; `date` without a fixed `-d` (ISO date or `@epoch`) or `-r`.
- `test-sleep`:
  - JS: `setTimeout(` and `setInterval(` (bare or via `window.`/`globalThis.`/`self.`), `waitForTimeout(`, `timers/promises`, and `sleep`/`date` in `exec`/`spawn` strings.
  - Python: `time.sleep(` and `asyncio.sleep(` not given a constant `<= 0`, `from time import sleep`, `from asyncio import sleep`, and `"sleep"` as a started program argument.
  - Shell: `sleep` in command position (including `eval`, `sh -c`, `bash -c`, `timeout`, `$(...)`, backticks and quoted scripts).

## What Is Free

- `clock.setTimeout(`, `Date.now = ...`, method definitions on fake objects/classes, `new Date('2026-01-01')`, `time.sleep(0)`, `asyncio.sleep(0)`, `date -d @1700000000`, `date -r file`, and runner/process timeout limits (`timeout 30 cmd`, `timeout=30`, `{ timeout: 5000 }`).
- Comments (`#` at start or after a blank outside quotes in sh/py; `//` and `/* ... */` outside quotes in JS) and JS regex literals.
- Plain words like `"sleep 5"` inside a message string may be reported; reword the message.

## The "Until This Holds" Helper (No Clock)

A test that must poll until a condition holds uses the single helper of its language. It counts tries instead of reading a clock and answers held or hung:

- JS: `async function until(ask, limit) { for (let i = 0; i < limit; i++) { if (await ask()) return true; await new Promise(r => setTimeout(r, 50)); } return false; }`
- Python: `def wait_until(ask, limit): for _ in range(limit): if ask(): return True; time.sleep(STEP); return False`
- Shell: `wait_until() { local tries=0 max=$1; shift; while [ "$tries" -lt "$max" ]; do "$@" && return 0; tries=$((tries + 1)); sleep 0.05; done; return 1; }`

## Allow List (`tools/testtime/allowed.tsv`)

Tab-separated `FILE`, `RULE`, `COUNT`, `REASON`, sorted by `FILE` then `RULE`, with `#` comments allowed. Use it only for the polling helper and tests of real clocks or real waiting.

- Count above or below `COUNT` is exit `1` (below prints `Take the line down.`).
- Missing file, missing reason, duplicate entry or unsorted list is exit `1`.
- With `--base REV`, added entries or grown counts are exit `1`. If `REV` has no list yet, the first list is accepted with a one-line notice.
- Output is `FILE:LINE: RULE: found text. What to do instead.`, sorted, followed by a count line. Exit `0` clean, `1` findings, `2` cannot judge (no git, unreadable file, bad revision, corrupt list, tab or line end in file name).
