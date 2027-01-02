#!/usr/bin/env bash
# Self-test of the c_perf rule and the perf harness (T076), the half that needs no counter, so it runs on the hosted runners: the fixtures
# build and run, two cold runs decide the same, the C library's bytes grow as they must, a run that fails has a status and no counts, and a
# worker without a counter says so in the probe and in each record. It judges no instruction count: selftest/perf.sh does, on the farm only.
# Needs bash, jq and tools/buck2.
. "$(dirname "${BASH_SOURCE[0]}")/../selftest/perf_fixtures.sh" || exit 1
[ -n "${fixtures:-}" ] || { echo "FAIL: selftest/perf_fixtures.sh gives no fixtures" >&2; exit 1; }
declare -F of records > /dev/null || { echo "FAIL: selftest/perf_fixtures.sh does not define of and records" >&2; exit 1; }

# The rule itself, on made-up counts: one instruction apart agrees, far apart and just past the bound does not, and so on.
echo null > "$out/null.json"
tool holds "$AGREE"'def run($cpu; $i1; $i2): [{n: 1000, instructions: $i1}, {n: 4000, instructions: $i2}]
    | map(. + {status: "ok", counter: "perf_event_open", input_len: .n, result: 7, libc_bytes: (.n * 3), cpu: $cpu});
  counts_agree(342312029; 342312028) and (counts_agree(342312029; 342312029 * 2) | not) and counts_agree(115051; 115051 + bound(115051; 115051))
  and (counts_agree(115051; 115051 + bound(115051; 115051) + 1) | not)
  and runs_agree(run("X"; 100000; 400000); run("X"; 100000; 400010)) and (runs_agree(run("X"; 100000; 400000); run("X"; 100000; 401000)) | not)
  and runs_agree(run("X"; 100000; 400000); run("Y"; 90000; 370000)) and runs_agree(run("X"; 100000; 400000); run("Y"; 700000; 950000))
  and runs_agree(run("X"; 100000; 400000); run(null; 100000; 1600000)) and runs_agree(run(null; 100000; 400000); run(null; 100000; 1600000))
  and all(run("X"; 100000; 400000), run("Y"; 100000; 400000) | (.[1].libc_bytes += 1), (.[0].result = 8), (.[1].input_len += 1), (.[1].n = 5000), (.[0].status = "crash");
    runs_agree(run("X"; 100000; 400000); .) | not)' "$out/null.json" ||
  fail "the rule for two runs does not say what it should on made-up counts"

# Two cold runs of `mmove` measured on the farm (#531), one on each of two processor families. The instruction counts and their ratio differ
# (3.38 against 1.37, the classes O(n) and O(log n)); everything the program decided is equal. They agree. With one byte more given to the C
# library in one run, they do not.
cat > "$out/families.json" <<'J'
[[{"name":"mmove_p","seed":7,"n":10000,"status":"ok","counter":"perf_event_open","errno":0,"input_len":10000,"instructions":484618,"libc_bytes":50005000,"result":98,"wall_ns_median":371706,"cpu":"AMD Ryzen 9 7950X 16-Core Processor","reps":[486180,484618,484620,484618,484618,484620,484618]},
  {"name":"mmove_p","seed":7,"n":40000,"status":"ok","counter":"perf_event_open","errno":0,"input_len":40000,"instructions":1635879,"libc_bytes":800020000,"result":97,"wall_ns_median":5635277,"cpu":"AMD Ryzen 9 7950X 16-Core Processor","reps":[1637446,1635879,1635877,1635879,1635880,1635880,1635878]}],
 [{"name":"mmove_p","seed":7,"n":10000,"status":"ok","counter":"perf_event_open","errno":0,"input_len":10000,"instructions":3584208,"libc_bytes":50005000,"result":98,"wall_ns_median":943625,"cpu":"Intel(R) Xeon(R) CPU E5-2690 v4 @ 2.60GHz","reps":[3585773,3584208,3584208,3584208,3584208,3584208,3584208]},
  {"name":"mmove_p","seed":7,"n":40000,"status":"ok","counter":"perf_event_open","errno":0,"input_len":40000,"instructions":4915474,"libc_bytes":800020000,"result":97,"wall_ns_median":16774117,"cpu":"Intel(R) Xeon(R) CPU E5-2690 v4 @ 2.60GHz","reps":[4917048,4915477,4915473,4915474,4915474,4915474,4915474]}]]
J
tool holds "$AGREE"'runs_agree(.[0]; .[1]) and (.[1][1].libc_bytes += 1 | runs_agree(.[0]; .[1]) | not)' "$out/families.json" ||
  fail "the rule for two runs on two processor families" "$out/families.json"

for f in $fixtures; do
  n="${f%%:*}"
  records "$n" || fail "$n: records"
  tool holds 'map(length) == [2, 2] and (map(map([.name, .seed, .n, .status, .counter, .errno, .input_len, .libc_bytes, .result, (.instructions == null)])) | .[0] == .[1])
    and (flatten | all(has("status") and has("n") and has("name")) and all(has("wall_ns_median") or .status != "ok"))' "$out/$n.json" || fail "$n: two cold runs did not decide the same"
done
for n in lin quad mmove; do
  tool holds 'flatten | all(.status == "ok" and (.glibc | text) != "" and (.glibc_tunables | text) != "")' "$out/$n.json" ||
    fail "$n: a record that is not ok, or has no glibc version or tunables" "$out/$n.json"
done
of quad 'all(.libc_bytes == 0)'
of mmove '(.[1].libc_bytes / .[0].libc_bytes) >= 12'
if tool holds '.[0] | all(.counter == "unavailable")' "$out/lin.json" > /dev/null 2>&1; then
  of lin 'all(((.errno | number) != 0 or one_of(.why) != "") and .instructions == null)'
  tool holds '.probe == "unavailable"' "$out/a.lin.probe" || fail "lin could not count, and the probe on the same worker could"
  echo "perf_records: this worker has no instruction counter, and the probe and the records say so"
else
  of lin 'all(.counter == "perf_event_open" and .errno == 0 and (.instructions | number) > 0)'
  tool holds '.probe == "perf_event_open"' "$out/a.lin.probe" || fail "lin counted, and the probe on the same worker could not"
  echo "perf_records: this worker counts instructions; the selftest perf judges the counts"
fi
of ovf 'map(.status) == ["gen-overflow", "gen-overflow"]'
of rerr 'map(.status) == ["run-error", "run-error"]'
of segv 'map([.status, .signal]) == [["crash", 11], ["crash", 11]]'
of wfd 'map(.status) == ["ok", "ok"]'
for n in ovf rerr segv; do of "$n" 'all((has("instructions") or has("libc_bytes")) | not)'; done
echo "perf_records selftest: ok ($(wc -w <<< "$fixtures") fixtures, no instruction count judged)"
