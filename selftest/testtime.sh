#!/usr/bin/env bash
# Self-test of tools/testtime.sh (#278): js, py and sh rules, comments, strings,
# allowed.tsv, --base, spaces/special names, the until(ask, what) helper and exit 2.
set -uo pipefail
export LC_ALL=C

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
checker="${TESTTIME_TOOL:-$root/tools/testtime.sh}"
out="$(mktemp -d "${TMPDIR:-/tmp}/testtime-selftest.XXXXXX")"
trap 'chmod -R u+w "$out" 2>/dev/null; rm -rf "$out"' EXIT

export GIT_CONFIG_GLOBAL=/dev/null GIT_CONFIG_NOSYSTEM=1 GIT_TERMINAL_PROMPT=0
export GIT_AUTHOR_NAME=selftest GIT_AUTHOR_EMAIL=selftest@example.invalid
export GIT_COMMITTER_NAME=selftest GIT_COMMITTER_EMAIL=selftest@example.invalid

cases=0 failures=0
fail() { echo "FAIL: $1" >&2; failures=$((failures + 1)); }
new_repo() { mkdir -p "$1"; git -C "$1" init -q -b main; git -C "$1" commit -q --allow-empty -m init; }
commit_all() { git -C "$1" add -A; git -C "$1" commit -q -m "$2"; }
run_check() { local log="$1"; shift; bash "$checker" "$@" >"$log" 2>&1; LAST_RC=$?; }

check_case() { # name rel want_rc want_rule want_text content
  cases=$((cases + 1))
  local name="$1" rel="$2" wrc="$3" wrule="$4" wtxt="$5" body="$6" log="$out/c$cases.log"
  mkdir -p "$repo/$(dirname "$rel")"
  printf '%s\n' "$body" >"$repo/$rel"
  run_check "$log" "$repo"
  if [ "$LAST_RC" != "$wrc" ]; then
    fail "$name: want rc=$wrc got $LAST_RC: $(tr '\n' ' ' <"$log")"
  elif [ -n "$wrule" ] && ! grep -q ": ${wrule}: " "$log"; then
    fail "$name: want rule $wrule got: $(tr '\n' ' ' <"$log")"
  elif [ -n "$wtxt" ] && ! grep -qF -- "$wtxt" "$log"; then
    fail "$name: want '$wtxt' got: $(tr '\n' ' ' <"$log")"
  fi
  rm -f "$repo/$rel"
}

repo="$out/repo"
new_repo "$repo"

# Table: name | relpath | rc | rule | expected substring | body
while IFS= read -r row; do
  [ -n "$row" ] && [ "${row#\#}" = "$row" ] || continue
  name=${row%%$'\t'*}; r=${row#*$'\t'}; rel=${r%%$'\t'*}; r=${r#*$'\t'}
  wrc=${r%%$'\t'*}; r=${r#*$'\t'}; wrule=${r%%$'\t'*}; r=${r#*$'\t'}
  wtxt=${r%%$'\t'*}; body=${r#*$'\t'}; body="${body//\\n/$'\n'}"
  check_case "$name" "$rel" "$wrc" "$wrule" "$wtxt" "$body"
done <<'EOF'
# Path filtering and shebang detection
non-test py ignored	src/clock.py	0			import time\ntime.monotonic()\ntime.sleep(5)
non-test js ignored	lib/timer.js	0			setTimeout(() => {}, 10); Date.now();
non-test sh ignored	scripts/run.sh	0			sleep 5\ndate +%s
under tests/	pkg/tests/helper.py	1	test-sleep		import time\ntime.sleep(1)
under test/	pkg/test/helper.js	1	test-real-clock		Date.now();
under selftest/	selftest/helper.sh	1	test-sleep		sleep 1
*_test.py	pkg/foo_test.py	1	test-real-clock		import time\ntime.time()
*-test.sh	pkg/foo-test.sh	1	test-sleep		sleep 2
test_*.py	pkg/test_foo.py	1	test-sleep		import time\ntime.sleep(0.1)
*.test.mjs	pkg/foo.test.mjs	1	test-real-clock		performance.now();
*.spec.js	pkg/foo.spec.js	1	test-sleep		setInterval(fn, 10);
shebang bash	selftest/run_probe	1	test-sleep		#!/usr/bin/env bash\nsleep 1
shebang python	tests/py_probe	1	test-real-clock		#!/usr/bin/env python3\nimport time\ntime.monotonic()
shebang node	tests/js_probe	1	test-sleep		#!/usr/bin/env node\nsetTimeout(fn, 5);
no shebang data	tests/fixture_blob	0			sleep 1\nDate.now()
c file ignored	tests/a_test.c	0			sleep(1); time(0);
# JavaScript faulty and clean
js performance.now()	tests/t.mjs	1	test-real-clock		const x = performance.now();
js timeOrigin	tests/t.mjs	1	test-real-clock		const x = performance.timeOrigin;
js Date.now()	tests/t.mjs	1	test-real-clock		const x = Date.now();
js new Date()	tests/t.mjs	1	test-real-clock		const d = new Date();
js new Date;	tests/t.mjs	1	test-real-clock		const d = new Date;
js new Date(/* c */)	tests/t.mjs	1	test-real-clock		const d = new Date(/* empty */);
js bare Date()	tests/t.mjs	1	test-real-clock		const s = Date();
js process.hrtime()	tests/t.mjs	1	test-real-clock		const t = process.hrtime();
js hrtime.bigint()	tests/t.mjs	1	test-real-clock		const t = process.hrtime.bigint();
js process.uptime()	tests/t.mjs	1	test-real-clock		const t = process.uptime();
js bare setTimeout	tests/t.mjs	1	test-sleep		setTimeout(() => {}, 10);
js window.setTimeout	tests/t.mjs	1	test-sleep		window.setTimeout(cb, 5);
js globalThis.setInterval	tests/t.mjs	1	test-sleep		globalThis.setInterval(cb, 5);
js self.setTimeout	tests/t.mjs	1	test-sleep		self.setTimeout(cb, 0);
js waitForTimeout	tests/t.mjs	1	test-sleep		await page.waitForTimeout(50);
js timers/promises	tests/t.mjs	1	test-sleep		import { setTimeout as s } from 'node:timers/promises';\nawait s(20);
js template Date.now	tests/t.mjs	1	test-real-clock		const s = `now=${Date.now()}`;
js evaluate setTimeout	tests/t.mjs	1	test-sleep		await page.evaluate(`setTimeout(done, ${delay})`);
js setContent script	tests/t.mjs	1	test-sleep		await page.setContent("<script>setTimeout(fn, 1);</script>");
js execSync sleep	tests/t.mjs	1	test-sleep		child.execSync('sleep 1');
js spawn bash date	tests/t.mjs	1	test-real-clock		spawn('bash', ['-c', 'date +%s']);
js regex then call	tests/t.mjs	1	test-real-clock		const re = /Date\.now\(\)/; const x = Date.now();
js Date.now assign free	tests/t.mjs	0			Date.now = () => 123;
js clock.now free	tests/t.mjs	0			const t = clock.now();
js clock.setTimeout free	tests/t.mjs	0			clock.setTimeout(cb, 10);
js fake Date method free	tests/t.mjs	0			const fake = { Date() { return 'fixed'; } };
js fake setTimeout method free	tests/t.mjs	0			class Fake { setTimeout(cb, ms) { return cb; } }
js new Date(arg) free	tests/t.mjs	0			const d = new Date('2026-01-01T00:00:00Z');
js runner timeout free	tests/t.mjs	0			test('ok', { timeout: 5000 }, () => {});
js line comment free	tests/t.mjs	0			// performance.now() setTimeout(a, 1)
js block comment free	tests/t.mjs	0			/* Date.now()\nsetInterval(fn, 1) */\nconst ok = 1;
js url not comment	tests/t.mjs	1	test-real-clock		const u = "https://example.invalid"; Date.now();
js regex literal free	tests/t.mjs	0			const re = /setTimeout\(|Date\.now\(\)|performance\.now\(\)/;
js regex class slash free	tests/t.mjs	0			const re = /[\/]setTimeout\(/; const msg = "ok";
js regex quote safe	tests/t.mjs	0			const re = /['"]/; // Date.now()
# Python faulty and clean
py time.time()	tests/t.py	1	test-real-clock		import time\nx = time.time()
py time.time_ns()	tests/t.py	1	test-real-clock		import time\nx = time.time_ns()
py time.time_ns ref	tests/t.py	1	test-real-clock		import time\nref = time.time_ns
py time.monotonic()	tests/t.py	1	test-real-clock		import time\nx = time.monotonic()
py time.monotonic_ns()	tests/t.py	1	test-real-clock		import time\nx = time.monotonic_ns()
py perf_counter	tests/t.py	1	test-real-clock		import time\nx = time.perf_counter()
py process_time_ns	tests/t.py	1	test-real-clock		import time\nx = time.process_time_ns()
py import time as	tests/t.py	1	test-real-clock	import time as	import time as t\nx = t.monotonic()
py from time import monotonic	tests/t.py	1	test-real-clock		from time import monotonic as m\nx = m()
py from datetime as	tests/t.py	1	test-real-clock		from datetime import datetime as d\nx = d.now()
py datetime.utcnow()	tests/t.py	1	test-real-clock		import datetime\nx = datetime.datetime.utcnow()
py datetime.today()	tests/t.py	1	test-real-clock		import datetime\nx = datetime.datetime.today()
py from time import sleep	tests/t.py	1	test-sleep		from time import sleep as s\ns(0.5)
py time.sleep(0.1)	tests/t.py	1	test-sleep		import time\ntime.sleep(0.1)
py asyncio.sleep(0.01)	tests/t.py	1	test-sleep		import asyncio\nawait asyncio.sleep(0.01)
py subprocess sleep	tests/t.py	1	test-sleep		import subprocess\nsubprocess.run(["sleep", "1"])
py subprocess bash sleep	tests/t.py	1	test-sleep		import subprocess\nsubprocess.run(['bash', '-c', 'echo ok; sleep 1'])
py subprocess sh date	tests/t.py	1	test-real-clock		import subprocess\nsubprocess.run(['/bin/sh', '-c', 'date +%s'])
py subprocess shell sleep	tests/t.py	1	test-sleep		import subprocess\nsubprocess.run('sleep 2', shell=True)
py time.sleep(0) free	tests/t.py	0			import time\ntime.sleep(0)
py asyncio.sleep(0.0) free	tests/t.py	0			import asyncio\nawait asyncio.sleep(0.0)
py timeout= free	tests/t.py	0			import subprocess\nsubprocess.run(['echo', 'hi'], timeout=30)
py comment free	tests/t.py	0			# time.sleep(1) time.time() datetime.now()
py hash inside string	tests/t.py	1	test-sleep		msg = "ok # " + "sleep"
py datetime fixed free	tests/t.py	0			from datetime import datetime\nd = datetime(2026, 1, 2, 3, 4, 5)
py monkeypatch free	tests/t.py	0			import time\nmp.setattr(time, 'monotonic', lambda: 0)
# Shell faulty and clean
sh $SECONDS	tests/t.sh	1	test-real-clock		echo "$SECONDS"
sh ${EPOCHREALTIME}	tests/t.sh	1	test-real-clock		start=${EPOCHREALTIME}
sh ${EPOCHSECONDS}	tests/t.sh	1	test-real-clock		echo "${EPOCHSECONDS}"
sh arithmetic SECONDS	tests/t.sh	1	test-real-clock		elapsed=$(( SECONDS - start ))
sh bare date	tests/t.sh	1	test-real-clock		now=$(date +%s)
sh assign subst date	tests/t.sh	1	test-real-clock		nonce="$(date +%s%N)-$$"
sh date -d now	tests/t.sh	1	test-real-clock		date -d 'now' +%s
sh date -d ago	tests/t.sh	1	test-real-clock		date -u -d "5 minutes ago" +%s
sh date -d yesterday	tests/t.sh	1	test-real-clock		date -d "2026-01-01 yesterday" +%s
sh date -d empty	tests/t.sh	1	test-real-clock		date -d "" +%s
sh date -d no day	tests/t.sh	1	test-real-clock		date -d "12:00" +%s
sh sleep	tests/t.sh	1	test-sleep		sleep 0.1
sh timeout sleep	tests/t.sh	1	test-sleep		timeout 10 sleep 1
sh bash -c sleep	tests/t.sh	1	test-sleep		bash -c 'echo hi; sleep 1'
sh sh -c date	tests/t.sh	1	test-real-clock		sh -c "date +%s"
sh env bash -c sleep	tests/t.sh	1	test-sleep		env bash -c 'sleep 1'
sh eval sleep	tests/t.sh	1	test-sleep		eval "sleep 1"
sh backtick date	tests/t.sh	1	test-real-clock		x=`date +%s`
sh subst in dquote	tests/t.sh	1	test-real-clock		echo "at $(date +%s)"
sh heredoc to bash	tests/t.sh	1	test-sleep		bash <<'EOF'\nsleep 2\nEOF
sh pipeline to sh	tests/t.sh	1	test-sleep		cat <<'EOF' | sh\nsleep 1\nEOF
sh date fixed -d free	tests/t.sh	0			date -d '2026-01-01 00:00:00Z' +%s
sh date epoch -d @ free	tests/t.sh	0			date -d @1700000000 +%s
sh date -r free	tests/t.sh	0			date -r ref.txt +%s
sh timeout cmd free	tests/t.sh	0			timeout 30 echo hello
sh comment free	tests/t.sh	0			# sleep 1; date +%s; echo $SECONDS
sh plain words free	tests/t.sh	0			echo "sleep 1 and date"
sh hash no blank	tests/t.sh	1	test-sleep		echo foo#bar; sleep 1
sh SECONDS_LEFT free	tests/t.sh	0			echo "$SECONDS_LEFT"
EOF

# File names with blanks work
check_case "file name with spaces" "tests/my test file.sh" 1 test-sleep "" "sleep 1"

# JS until(ask, what) helper: callers quiet, helper needs list line, page loop caught
hrepo="$out/helper_repo"
new_repo "$hrepo"
mkdir -p "$hrepo/tests" "$hrepo/tools/testtime"
printf 'export async function until(ask, what) {\n  for (let i = 0; i < 50; i++) {\n    if (await ask()) return what;\n    await new Promise(r => setTimeout(r, 10));\n  }\n  throw new Error("hung");\n}\n' >"$hrepo/tests/until.mjs"
printf 'import { until } from "./until.mjs";\nexport async function check(page) { return until(() => page.evaluate("window.ready"), "page"); }\n' >"$hrepo/tests/page.test.mjs"
printf 'import { until } from "./until.mjs";\nexport async function check(worker) { return until(() => worker.ask("done"), "worker"); }\n' >"$hrepo/tests/worker.test.mjs"
printf 'tests/until.mjs\ttest-sleep\t1\tonly polling helper\n' >"$hrepo/tools/testtime/allowed.tsv"
commit_all "$hrepo" "helper"
cases=$((cases + 1))
run_check "$out/helper_ok.log" "$hrepo"
[ "$LAST_RC" = 0 ] || fail "helper: callers + listed helper failed: $(cat "$out/helper_ok.log")"
cases=$((cases + 1))
printf 'export async function bad(page) { await page.evaluate("while (!ok) setTimeout(step, 5);"); }\n' >"$hrepo/tests/page_loop.test.mjs"
run_check "$out/helper_bad.log" "$hrepo"
[ "$LAST_RC" = 1 ] && grep -q "page_loop.test.mjs:1: test-sleep:" "$out/helper_bad.log" || fail "helper: page loop not caught: $(cat "$out/helper_bad.log")"

# Allow list rules and --base REV
lrepo="$out/list_repo"
new_repo "$lrepo"
mkdir -p "$lrepo/tests" "$lrepo/tools/testtime"
printf 'sleep 1\nsleep 2\n' >"$lrepo/tests/a.sh"
printf 'echo ok\n' >"$lrepo/tests/b.sh"
printf 'int main(void) { return 0; }\n' >"$lrepo/tests/c_test.c"
printf '# allowed list\ntests/a.sh\ttest-sleep\t2\treal wait test\ntests/c_test.c\ttest-sleep\t1\tchecked by C tool\n' >"$lrepo/tools/testtime/allowed.tsv"
commit_all "$lrepo" "base list"
nolist_rev="$(git -C "$lrepo" rev-list --max-parents=0 HEAD)"
base_rev="$(git -C "$lrepo" rev-parse HEAD)"

expect_list() { # name want_rc want_text args...
  cases=$((cases + 1))
  local name="$1" wrc="$2" wtxt="$3"; shift 3
  run_check "$out/l$cases.log" "$@"
  if [ "$LAST_RC" != "$wrc" ]; then fail "$name: want rc=$wrc got $LAST_RC: $(cat "$out/l$cases.log")"
  elif [ -n "$wtxt" ] && ! grep -qF -- "$wtxt" "$out/l$cases.log"; then fail "$name: want '$wtxt' got: $(cat "$out/l$cases.log")"; fi
}
expect_list "list exact + C entry" 0 "" "$lrepo"
printf 'sleep 1\nsleep 2\nsleep 3\n' >"$lrepo/tests/a.sh"
expect_list "list count above" 1 "test-sleep" "$lrepo"
printf 'sleep 1\n' >"$lrepo/tests/a.sh"
expect_list "list count below" 1 "Take the line down" "$lrepo"
printf 'sleep 1\nsleep 2\n' >"$lrepo/tests/a.sh"
printf 'tests/missing.sh\ttest-sleep\t1\tgone\n' >"$out/bad_missing.tsv"
expect_list "list missing file" 1 "does not exist" --list "$out/bad_missing.tsv" "$lrepo"
printf 'tests/a.sh\ttest-sleep\t2\tone\ntests/a.sh\ttest-sleep\t2\ttwo\n' >"$out/bad_dup.tsv"
expect_list "list duplicate" 1 "duplicate" --list "$out/bad_dup.tsv" "$lrepo"
printf 'tests/a.sh\ttest-sleep\t2\t\n' >"$out/bad_reason.tsv"
expect_list "list missing reason" 1 "missing reason" --list "$out/bad_reason.tsv" "$lrepo"
printf 'tests/b.sh\ttest-sleep\t1\tsecond\ntests/a.sh\ttest-sleep\t2\tfirst\n' >"$out/bad_sort.tsv"
expect_list "list unsorted" 1 "not sorted" --list "$out/bad_sort.tsv" "$lrepo"
printf 'tests/a.sh\ttest-sleep\tnotnum\treason\n' >"$out/bad_corrupt.tsv"
expect_list "list corrupt count" 2 "" --list "$out/bad_corrupt.tsv" "$lrepo"
printf 'tests/a.sh\ttest-unknown\t1\treason\n' >"$out/bad_rule.tsv"
expect_list "list unknown rule" 2 "" --list "$out/bad_rule.tsv" "$lrepo"
expect_list "base no list yet" 0 "first list accepted" --base "$nolist_rev" "$lrepo"
expect_list "base unchanged" 0 "" --base "$base_rev" "$lrepo"
printf 'tests/a.sh\ttest-sleep\t3\tgrown\ntests/c_test.c\ttest-sleep\t1\tchecked by C tool\n' >"$lrepo/tools/testtime/allowed.tsv"
expect_list "base count grown" 1 "count grown" --base "$base_rev" "$lrepo"
printf 'tests/a.sh\ttest-sleep\t2\treal wait test\ntests/b.sh\ttest-sleep\t1\tadded\ntests/c_test.c\ttest-sleep\t1\tchecked by C tool\n' >"$lrepo/tools/testtime/allowed.tsv"
expect_list "base line added" 1 "entry added" --base "$base_rev" "$lrepo"
expect_list "exit2 bad rev" 2 "" --base "no-such-rev-xyz" "$lrepo"
expect_list "exit2 missing --list" 2 "" --list "$out/no_such.tsv" "$lrepo"
mkdir -p "$out/nogit"
GIT_CEILING_DIRECTORIES="$out" expect_list "exit2 no git" 2 "" "$out/nogit"

# Tab in file name -> exit 2; unreadable file -> exit 2
trepo="$out/tab_repo"; new_repo "$trepo"; mkdir -p "$trepo/tests"
printf 'echo ok\n' >"$trepo/tests/a	b.sh"; expect_list "exit2 tab in filename" 2 "" "$trepo"
if [ "$(id -u)" -ne 0 ]; then
  urepo="$out/unreadable_repo"; new_repo "$urepo"; mkdir -p "$urepo/tests"
  printf 'echo ok\n' >"$urepo/tests/lock.sh"; chmod 000 "$urepo/tests/lock.sh"
  expect_list "exit2 unreadable file" 2 "" "$urepo"
fi

if [ "$failures" != 0 ]; then
  echo "selftest/testtime.sh: $failures failed out of $cases cases" >&2
  exit 1
fi
echo "selftest/testtime.sh: $cases cases ok"
