#!/usr/bin/env bash
# Self-test of the worker image in every action key (#363, docs/trust.md "Worker image"). Run by
# selftest/product_checks.sh. Needs bash, git, jq, tools/buck2 and the RE farm.
#
# The gate pins the image the RE workers run (`[rbe] worker_image_digest` in .buckconfig); toolchains/BUCK sends it as
# the platform property `sb.worker_image`, which is part of the action digest. The steps build one of the gate's C programs and
# evidence (compile, facts, test run) of a scratch copy with a fresh nonce, so each of their actions runs:
# Each step is a build in a copy of the project, with a daemon of its own:
#   1. with the pin: every action that runs on RE carries the pinned image (what-ran shows no properties for a cache hit);
#   2. with the pin, `buck2 test` of the c_test: its test runs on RE through the test profile with the pinned image (#408);
#   3. without the pin: every one of those actions, and every cache hit of the toolchain, has another digest;
#   4. with an image no worker runs: the first actions get a third digest and never run (they wait on the queue), and SIGINT then cancels
#      the build: the client exits by itself with Buck2's code for an interrupted command, and the daemon then runs no command,
#      so a pin that disagrees with the farm can only stop a grade, never reuse a result of another image.
set -uo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$root"
# shellcheck source=tools/testtime/until.sh
. "$root/tools/testtime/until.sh"
B=(tools/buck2)
scratch="selftest/scratch_wi"
pkg="//$scratch/p"
out="$(mktemp -d)"
proj="$out/proj"
OTHER="sha256:$(printf '0%.0s' $(seq 64))"
cleanup() {
  [ -x "$proj/tools/buck2" ] && (cd "$proj" && tools/buck2 kill > /dev/null 2>&1)
  rm -rf "$scratch" "$out"
}
trap cleanup EXIT

step=0
fail() { echo "FAIL [$step]: $1" >&2; [ -n "${2:-}" ] && { echo "---- output ----" >&2; tail -n 40 "$2" >&2; }; exit 1; }
begin() { step=$((step + 1)); echo "[$step] $1"; CUR="$1"; }
strip_ansi() { sed 's/\x1b\[[0-9;]*m//g'; }
tool() { bash selftest/tool.sh "$@"; }
in_proj() { (cd "$proj" && "${B[@]}" "$@"); }

ran() {  # ran <out.json> [what-ran args]: the last command's actions of the current directory's project, as {identity, executor, digest, image}
  "${B[@]}" log what-ran --format json "${@:2}" 2> "$out/ran.err" | jq -s 'map({identity, executor: (.reproducer.executor | ascii_downcase)} + (.reproducer.details | {digest, image: .platform_properties["sb.worker_image"]}))' > "$1" || fail "$CUR: what-ran" "$out/ran.err"
}

pin="$(tool pin .buckconfig)" || fail "the gate's .buckconfig pins no worker image ([rbe] worker_image_digest = sha256:<64 hex>)"
targets=("$pkg:program" "$pkg:lib_facts" "$pkg:lib_test_results")

rm -rf "$scratch"
mkdir -p "$scratch/p"
cp native/scan/main.c "$scratch/p/"
cp examples/hello/hello.c examples/hello/hello.h examples/hello/hello_test.c "$scratch/p/"
cat > "$scratch/p/BUCK" <<'EOF'
load("@gate//rules:c.bzl", "c_library", "c_test")
load("//native:c.bzl", "rigor_c_binary")

rigor_c_binary(name = "program", srcs = ["main.c"], deps = ["//native/scan:scan_lib", "//native/lib/base:base_lib", "//native/src:rigor_lib"])
c_library(name = "lib", srcs = ["hello.c"], headers = ["hello.h"])
c_test(name = "lib_test", srcs = ["hello_test.c"], deps = [":lib"])
EOF
nonce="$(cat /proc/sys/kernel/random/uuid)-$$"
printf '\nconst char selftest_nonce[] = "%s";\n' "$nonce" >> "$scratch/p/main.c"
printf '\n/* nonce %s */\n' "$nonce" >> "$scratch/p/hello.c"
# In the suite's name, so the test binary and its results change too (a comment alone leaves the objects as they were).
sed -i "s/CTEST_SUITE(\"hello\"/CTEST_SUITE(\"hello_${nonce//-/_}\"/" "$scratch/p/hello_test.c"
grep -q "CTEST_SUITE(\"hello_${nonce//-/_}\"" "$scratch/p/hello_test.c" || fail "no nonce in the test suite's name"

begin "with the pin ($pin): every action of the program and the evidence runs on RE with sb.worker_image = the pin"
mkdir -p "$proj"
git ls-files -z | tar --null -T - -cf - | tar -xf - -C "$proj" || fail "$CUR: copy the project"
cp -R "$scratch" "$proj/selftest/"
in_proj build "${targets[@]}" 2>&1 | strip_ansi > "$out/pinned.log"
[ "${PIPESTATUS[0]}" = 0 ] || fail "$CUR: build" "$out/pinned.log"
(cd "$proj" && ran "$out/pinned.json") || exit 1
in_proj kill > /dev/null 2>&1
# what-ran shows no properties for a cache hit; step 2 compares its digest.
tool holds --arg pin "$pin" '(map(select(.executor | startswith("cache") | not)) | all((.executor | startswith("re")) and .image == $pin))
  and ([.[] | select(.executor | startswith("re")) | .identity | capture("^[^ ]*?:(?<target>[^ ]+) ").target] as $ran
    | all("program", "lib", "lib_facts", "lib_test", "lib_test_results"; . as $target | any($ran[]; . == $target)))' "$out/pinned.json" || fail "$CUR"
tool say --arg pin "$pin" '[.[] | select(.executor | startswith("re"))] | "  \(length) actions ran on RE, every one with sb.worker_image \($pin)"' "$out/pinned.json"

begin "with the pin: buck2 test of the c_test runs its test on RE through the test profile, with sb.worker_image = the pin (#408)"
in_proj test "$pkg:lib_test" 2>&1 | strip_ansi > "$out/test.log"
[ "${PIPESTATUS[0]}" = 0 ] || fail "$CUR: test" "$out/test.log"
(cd "$proj" && ran "$out/tested.json") || exit 1
# Step 1 built the test binary, so what runs on RE now is the test itself: through the remote test profile.
tool holds --arg pin "$pin" 'map(select(.executor | startswith("re"))) as $runs | $runs != [] and all($runs[]; .image == $pin)' "$out/tested.json" || fail "$CUR" "$out/tested.json"
tool say '"  \(map(select(.executor | startswith("re"))) | length) run(s) on RE, every one with the pinned image: \(map(select(.executor | startswith("re")) | .identity) | join(", "))"' "$out/tested.json"
in_proj kill > /dev/null 2>&1

begin "without the pin: every one of those actions has another digest"
sed -i '/worker_image_digest = /d' "$proj/.buckconfig"
! grep -q '^[^#]*worker_image_digest' "$proj/.buckconfig" || fail "$CUR: the copy still pins an image"
in_proj build "${targets[@]}" 2>&1 | strip_ansi > "$out/unpinned.log"
[ "${PIPESTATUS[0]}" = 0 ] || fail "$CUR: build" "$out/unpinned.log"
(cd "$proj" && ran "$out/unpinned.json") || exit 1
# The `#hash` in an identity names the configuration, and the platform is part of it.
tool holds 'def names: map(.identity | gsub("#[0-9a-f]+\\)"; ")")); def digests: map(.digest | text);
  . as [$pinned, $unpinned] | $pinned != [] and all($pinned[], $unpinned[]; .executor | startswith("re") or startswith("cache"))
    and any($pinned[]; .identity | contains("(fetched_tree ")) and all($unpinned[] | select(.executor | startswith("re")); .image == null)
    and ($pinned | names) - ($unpinned | names) == [] and ($pinned | digests) - ($unpinned | digests) == ($pinned | digests)' "$out/pinned.json" "$out/unpinned.json" || fail "$CUR"
tool say '"  all \(.[0] | length) actions have another digest without the pin"' "$out/pinned.json" "$out/unpinned.json"
in_proj kill > /dev/null 2>&1

begin "pinned to an image no worker runs ($OTHER): the first actions get a third digest and never run"
sed "s/$pin/$OTHER/" .buckconfig > "$proj/.buckconfig"
[ "$(tool pin "$proj/.buckconfig")" = "$OTHER" ] || fail "$CUR: the copy does not pin $OTHER"
# The build runs in the background with an event log of its own, and the step waits for the event that puts an action on the RE queue,
# however long a cold daemon on a loaded host takes to get there (#557); QUEUE_WAIT only stops a step that hangs. Load can slow the build
# but cannot end it, so the build must then still be running, and still be running STILL_WAIT seconds later: it waits on the queue.
QUEUE_WAIT=600 STILL_WAIT=10
(cd "$proj" && exec "${B[@]}" build --event-log "$out/other.json-lines" "$pkg:lib") > "$out/other.log" 2>&1 &
build_pid=$!
queued_digests() { [ -f "$out/other.json-lines" ] && jq -R -c 'fromjson? | .. | objects | .ExecutorStage?.stage?.Re?.stage?.Queue? | objects | .action_digest | select(. != null and . != "")' "$out/other.json-lines" | sort -u | jq -s .; }
_queued_or_gone() {
  ! kill -0 "$build_pid" 2> /dev/null && return 0
  queued_digests > "$out/queued.json" 2> /dev/null && [ "$(jq length "$out/queued.json")" -gt 0 ]
}
until_holds --tries "$QUEUE_WAIT" --pause 1 _queued_or_gone \
  || { kill "$build_pid"; wait "$build_pid"; fail "$CUR: no action reached the RE queue after $QUEUE_WAIT tries" "$out/other.log"; }
kill -0 "$build_pid" 2> /dev/null || { wait "$build_pid"; fail "$CUR: the build ended by itself (exit $?), it did not wait on the queue" "$out/other.log"; }
echo "  an action reached the RE queue"
sleep "$STILL_WAIT"
kill -0 "$build_pid" 2> /dev/null || { wait "$build_pid"; fail "$CUR: the build ended by itself (exit $?) after its action was queued" "$out/other.log"; }
# Stopped as Ctrl-C stops it: SIGINT to the client, which must then exit by itself within STOP_WAIT. SIGTERM and a killed daemon left the
# queued operations on the scheduler's queue until its own timeout (#782). On SIGINT the pinned Buck2 client drops the command's stream and
# exits with its code for an interrupted command, 141 (Buck2 swaps the codes of SIGINT and SIGPIPE: a broken pipe is 130), without writing
# to its event log; the daemon then cancels the command it ran for that stream. The step passes only when the client exits 141 and the
# daemon, still running, reports no active command within STOP_WAIT. It prints the event-log records after SIGINT and every record of a
# cancellation or an interruption.
STOP_WAIT=30 INTERRUPTED=141
logged_at_stop="$(wc -l < "$out/other.json-lines")"
kill -INT "$build_pid"
timeout "$STOP_WAIT" tail --pid="$build_pid" -f /dev/null \
  || { kill -KILL "$build_pid"; wait "$build_pid"; fail "$CUR: the build did not exit within $STOP_WAIT s of SIGINT" "$out/other.log"; }
wait "$build_pid"
stopped=$?
echo "  the build exited by itself (exit $stopped) within $STOP_WAIT s of SIGINT; its last output:"
strip_ansi < "$out/other.log" | grep -v '^[[:space:]]*$' | tail -n 6 | sed 's/^/    /'
tail -n "+$((logged_at_stop + 1))" "$out/other.json-lines" > "$out/after_stop.json-lines"
echo "  $(wc -l < "$out/after_stop.json-lines") event-log record(s) written after SIGINT, by kind:"
jq -R -r 'fromjson? | try (.Event.data? // . | to_entries[0] | "\(.key) \(.value.data? // {} | keys | join(","))") catch "other"' "$out/after_stop.json-lines" \
  | uniq -c | head -n 20 | sed 's/^/    /'
jq -R -c 'fromjson? | select([(.. | objects | keys[]), (.. | strings)] | any(test("cancel|interrupt"; "i")))' "$out/other.json-lines" \
  > "$out/cancelled.json-lines"
echo "  $(wc -l < "$out/cancelled.json-lines") event-log record(s) of a cancellation or an interruption:"
cut -c 1-300 "$out/cancelled.json-lines" | head -n 8 | sed 's/^/    /'
[ "$stopped" = "$INTERRUPTED" ] \
  || fail "$CUR: the client exited $stopped after SIGINT, not $INTERRUPTED, Buck2's code for a command that SIGINT interrupted" "$out/other.log"
active_commands() { in_proj status 2> "$out/status.err" | jq -c '.active_commands'; }
active=""
_no_active_commands() {
  active="$(active_commands)" || return 0
  [ "$active" = "[]" ]
}
until_holds --tries "$STOP_WAIT" --pause 1 _no_active_commands || true
echo "  the daemon's active commands after the client exited: ${active:-no answer}"
[ "$active" = "[]" ] \
  || fail "$CUR: the daemon still runs the interrupted command, or did not answer, $STOP_WAIT s after the client exited" "$out/status.err"
queued_digests > "$out/queued.json" || fail "$CUR: the event log" "$out/other.log"
in_proj kill > /dev/null 2>&1
tool holds '.[2] as $queued | $queued != [] and all(.[0, 1]; . != [] and $queued - map(.digest | text) == $queued)' "$out/pinned.json" "$out/unpinned.json" "$out/queued.json" || fail "$CUR"
tool say '"  queued, and never run while the build waited on the queue: \(join(", "))"' "$out/queued.json"

echo "ALL CHECKS PASSED ($step)"
