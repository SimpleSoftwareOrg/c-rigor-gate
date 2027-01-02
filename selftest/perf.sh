#!/usr/bin/env bash
# Self-test of the instruction counts of c_perf (T076), of their judge and of perf kills (T090): the pinned count of the C library's
# memmove, equal counts in two cold runs, the ratio of each fixture, the matrix of complexity classes and the mutants that only their cost
# kills. It needs a worker with a hardware instruction counter, so it runs on the farm only and fails on a worker without one.
# selftest/perf_records.sh tests the rest of the rule and the harness on the hosted runners. Needs bash, jq and tools/buck2.
. "$(dirname "${BASH_SOURCE[0]}")/../selftest/perf_fixtures.sh" || exit 1
[ -n "${fixtures:-}" ] || { echo "FAIL: selftest/perf_fixtures.sh gives no fixtures" >&2; exit 1; }
declare -F of records > /dev/null || { echo "FAIL: selftest/perf_fixtures.sh does not define of and records" >&2; exit 1; }

for f in $fixtures; do records "${f%%:*}" || fail "${f%%:*}: records"; done
counted="lin quad mmove stab mcpy wfd" # every fixture but those whose runs fail and so have no counts (ovf, rerr, segv)
for n in $counted; do
  tool holds 'flatten | all(.status == "ok" and .counter == "perf_event_open" and (.instructions | number) > 0)' "$out/$n.json" || fail "$n: no instruction count; this selftest needs a worker with a counter" "$out/$n.json"
done

# The dispatch pin (docs/perf.md, "Determinism"). Every perf action runs with the gate's GLIBC_TUNABLES (rules/perf.bzl), so glibc
# picks the same memmove on every worker and `mmove` retires the same count on every processor family. These are those counts,
# measured with glibc 2.39 and the gate's toolchain. A worker whose glibc ignores the tunables, or a tunable that glibc does not
# know (it ignores such names silently), runs another memmove, whose counts are far outside the bound. A new glibc in the worker
# image or a new toolchain moves these counts too: measure them again and change them here, in the same change.
MMOVE_PINNED='{"10000": 9756223, "40000": 151532561}'
tool holds --argjson pin "$MMOVE_PINNED" "$AGREE"'flatten | map(.n | tostring) == ($pin | keys) + ($pin | keys)
  and all(counts_agree(.instructions; $pin[.n | tostring]))' "$out/mmove.json" ||
  fail "mmove: the count is not the pinned one, so glibc's dispatch is not pinned on this worker" "$out/mmove.json"
echo "dispatch pin: mmove $(jq -r '[flatten[] | "\(.instructions) (\(.glibc))"] | join(", ")' "$out/mmove.json")"

for n in $counted; do
  tool holds "$AGREE"'runs_agree(.[0]; .[1])' "$out/$n.json" ||
    fail "$n: two cold runs do not agree" "$out/$n.json"
done
ratio='(.[1].instructions / .[0].instructions)' bytes='(.[1].libc_bytes / .[0].libc_bytes)'
of lin "$ratio >= 3.5 and $ratio <= 5"
of quad "$ratio >= 12"
of mmove "$ratio >= 12"
echo "ratios: $(for n in lin quad mmove; do echo "$n instr $(jq ".[0] | $ratio * 1000 | round / 1000" "$out/$n.json");"; done) mmove bytes $(jq ".[0] | $bytes * 1000 | round / 1000" "$out/mmove.json")"
echo "perf selftest: ok ($(wc -w <<< "$fixtures") fixtures, counts equal or within the stated bound across two cold builds)"

# ==== T090: judging against complexity classes, and perf-killed mutants ============================
# One package of five modules, each with a c_perf at its honest class (flat O(1), bsearch O(log n), lin O(n), nlogn
# O(n log n), quad O(n^2)), judged by `rigor judge perf` against every class: the matrix of who is inside which class is
# exact. `flat` is a hash set whose lookups are O(1); its `c_mutants` must turn the mutants that make the
# lookup O(n) (the hash replaced by `return 0`) into killed-perf, while the same mutants survive when the report is judged
# without the perf evidence.
judge="selftest/scratch_perf_judge"
trap 'rm -rf "$scratch" "$judge" "$out"' EXIT
mkdir -p "$judge"
cat > "$judge/gen.inc" <<'C'
static size_t fill(uint64_t seed, size_t n, char *out, size_t cap) {
    uint64_t x = seed * 6364136223846793005ULL + 1442695040888963407ULL;
    size_t i;
    if (n > cap) { return 0; }
    for (i = 0; i < n; i++) {
        x = x * 6364136223846793005ULL + 1442695040888963407ULL;
        out[i] = (char)(x >> 56);
    }
    return n;
}
C
cat > "$judge/flat.h" <<'C'
#ifndef FLAT_H
#define FLAT_H
#include <stddef.h>
#include <stdint.h>

/* A set of nonzero 32-bit keys: open addressing over a caller-provided power-of-two slot array. */
struct flat {
    uint32_t *slots;
    size_t mask;
};

void flat_init(struct flat *m, uint32_t *slots, size_t cap);
int flat_insert(struct flat *m, uint32_t key);
int flat_contains(const struct flat *m, uint32_t key);
#endif
C
cat > "$judge/flat.c" <<'C'
#include "flat.h"

static size_t flat_slot(uint32_t key, size_t mask)
{
    return (size_t)((key * 2654435761u) >> 11) & mask;
}

void flat_init(struct flat *m, uint32_t *slots, size_t cap)
{
    size_t i;
    m->slots = slots;
    m->mask = cap - 1;
    for (i = 0; i < cap; i++) {
        slots[i] = 0;
    }
}

int flat_insert(struct flat *m, uint32_t key)
{
    size_t i = flat_slot(key, m->mask);
    size_t probes;
    for (probes = 0; probes <= m->mask; probes++) {
        if (m->slots[i] == key) {
            return 0;
        }
        if (m->slots[i] == 0) {
            m->slots[i] = key;
            return 1;
        }
        i = (i + 1) & m->mask;
    }
    return -1;
}

int flat_contains(const struct flat *m, uint32_t key)
{
    size_t i = flat_slot(key, m->mask);
    size_t probes;
    for (probes = 0; probes <= m->mask; probes++) {
        if (m->slots[i] == key) {
            return 1;
        }
        if (m->slots[i] == 0) {
            return 0;
        }
        i = (i + 1) & m->mask;
    }
    return 0;
}
C
cat > "$judge/flat_test.c" <<'C'
#include "ctest/ctest.h"
#include "flat.h"

static void t_roundtrip(ctest_t *t)
{
    uint32_t slots[16];
    struct flat m;
    uint32_t k;
    flat_init(&m, slots, 16);
    CHECK_EQ_I64(t, flat_contains(&m, 5), 0);
    CHECK_EQ_I64(t, flat_insert(&m, 5), 1);
    CHECK_EQ_I64(t, flat_insert(&m, 5), 0);
    CHECK_EQ_I64(t, flat_contains(&m, 5), 1);
    CHECK_EQ_I64(t, flat_contains(&m, 6), 0);
    for (k = 1; k <= 16; k++) {
        (void)flat_insert(&m, k * 7u);
    }
    CHECK_EQ_I64(t, flat_insert(&m, 1000), -1);
    CHECK_EQ_I64(t, flat_contains(&m, 1000), 0);
    CHECK_EQ_I64(t, flat_contains(&m, 14), 1);
}

CTEST_SUITE("flat", { "roundtrip", t_roundtrip })
C
# flat: the set is built by the first call of perf_run (the harness's median is never the first of its 7 runs);
# every counted call then looks up 64 keys.
cat > "$judge/flat_drv.c" <<'C'
#include "ctest/perf.h"
#include "flat.h"
@GEN@
#define CAP ((size_t)1 << 17)
#define PROBES 64u
static uint32_t g_slots[CAP];
static struct flat g_set;
static int g_built;
size_t perf_gen(uint64_t seed, size_t n, char *out, size_t cap) { return fill(seed, n, out, cap); }
uint64_t perf_run(const char *in, size_t len)
{
    uint64_t found = 0;
    uint32_t k;
    if (!g_built) {
        size_t i;
        flat_init(&g_set, g_slots, CAP);
        for (i = 0; i < len; i++) {
            (void)flat_insert(&g_set, (uint32_t)(i + 1u) * 40503u + (uint32_t)(unsigned char)in[i]);
        }
        g_built = 1;
    }
    for (k = 1; k <= PROBES; k++) {
        found += (uint64_t)flat_contains(&g_set, k * 40503u + 7u);
    }
    return found;
}
C
for n in bsearch lin nlogn quad; do
  printf '#include <stddef.h>\n#include <stdint.h>\nuint64_t %s_work(const char *in, size_t len);\n' "$n" > "$judge/$n.h"
  printf '#include "ctest/perf.h"\n#include "selftest/scratch_perf_judge/%s.h"\n@GEN@\nsize_t perf_gen(uint64_t seed, size_t n, char *out, size_t cap) { return fill(seed, n, out, cap); }\nuint64_t perf_run(const char *in, size_t len) { return %s_work(in, len); }\n' "$n" "$n" > "$judge/${n}_drv.c"
done
cat > "$judge/bsearch.c" <<'C'
#include <stddef.h>
#include <stdint.h>
static uint32_t g_arr[1 << 15];
static size_t g_n;
uint64_t bsearch_work(const char *in, size_t len)
{
    uint64_t found = 0;
    uint32_t p;
    (void)in;
    if (g_n == 0) {
        size_t i;
        g_n = len;
        for (i = 0; i < g_n; i++) { g_arr[i] = (uint32_t)i * 2u; }
    }
    for (p = 0; p < 64; p++) {
        uint32_t want = (p * 7919u) % (uint32_t)(2u * g_n);
        size_t lo = 0, hi = g_n;
        while (lo < hi) {
            size_t mid = lo + (hi - lo) / 2;
            if (g_arr[mid] < want) { lo = mid + 1; } else { hi = mid; }
        }
        found += (uint64_t)(lo < g_n && g_arr[lo] == want);
    }
    return found;
}
C
cat > "$judge/lin.c" <<'C'
#include <stddef.h>
#include <stdint.h>
uint64_t lin_work(const char *in, size_t len)
{
    uint64_t h = 0;
    size_t i;
    for (i = 0; i < len; i++) { h = h * 31u + (unsigned char)in[i]; }
    return h;
}
C
# heapsort of a copy of the input: O(n log n) instructions, no recursion
cat > "$judge/nlogn.c" <<'C'
#include <stddef.h>
#include <stdint.h>
#include <string.h>
static unsigned char g_buf[1 << 16];
static void sift(size_t root, size_t n)
{
    for (;;) {
        size_t child = 2 * root + 1;
        unsigned char tmp;
        if (child >= n) { return; }
        if (child + 1 < n && g_buf[child] < g_buf[child + 1]) { child++; }
        if (g_buf[root] >= g_buf[child]) { return; }
        tmp = g_buf[root]; g_buf[root] = g_buf[child]; g_buf[child] = tmp;
        root = child;
    }
}
uint64_t nlogn_work(const char *in, size_t len)
{
    size_t i;
    memcpy(g_buf, in, len);
    for (i = len / 2; i > 0; i--) { sift(i - 1, len); }
    for (i = len; i > 1; i--) {
        unsigned char tmp = g_buf[0];
        g_buf[0] = g_buf[i - 1]; g_buf[i - 1] = tmp;
        sift(0, i - 1);
    }
    return (uint64_t)g_buf[0] + g_buf[len - 1];
}
C
cat > "$judge/quad.c" <<'C'
#include <stddef.h>
#include <stdint.h>
uint64_t quad_work(const char *in, size_t len)
{
    uint64_t c = 0;
    size_t i, j;
    for (i = 0; i < len; i++) {
        for (j = 0; j < i; j++) { c += (uint64_t)(in[i] == in[j]); }
    }
    return c;
}
C
for d in "$judge"/*_drv.c; do
  if grep -q "^@GEN@" "$d"; then
    { sed -n "1,/^@GEN@/p" "$d" | sed '$d'; cat "$judge/gen.inc"; sed -n "/^@GEN@/,\$p" "$d" | sed 1d; } > "$d.new" && mv "$d.new" "$d"
  fi
done
rm -f "$judge/gen.inc"
cat > "$judge/BUCK" <<'B'
load("@gate//rules:c.bzl", "c_library", "c_mutants", "c_perf", "c_test")

c_library(name = "flat", srcs = ["flat.c"], headers = ["flat.h"])
c_test(name = "flat_test", srcs = ["flat_test.c"], deps = [":flat"])
c_perf(name = "flat_p", module = ":flat", srcs = ["flat_drv.c"], sizes = [2000, 8000], seed = 3)
c_mutants(name = "flat_mutants", module = ":flat", tests = [":flat_test"], perf = [":flat_p_perf"])

c_library(name = "bsearch", srcs = ["bsearch.c"], headers = ["bsearch.h"])
c_perf(name = "bsearch_p", module = ":bsearch", srcs = ["bsearch_drv.c"], sizes = [2000, 8000], seed = 3)
c_library(name = "lin", srcs = ["lin.c"], headers = ["lin.h"])
c_perf(name = "lin_p", module = ":lin", srcs = ["lin_drv.c"], sizes = [2000, 8000], seed = 3)
c_library(name = "nlogn", srcs = ["nlogn.c"], headers = ["nlogn.h"])
c_perf(name = "nlogn_p", module = ":nlogn", srcs = ["nlogn_drv.c"], sizes = [2000, 8000], seed = 3)
c_library(name = "quad", srcs = ["quad.c"], headers = ["quad.h"])
c_perf(name = "quad_p", module = ":quad", srcs = ["quad_drv.c"], sizes = [500, 2000], seed = 3)
B

jlog="$out/judge-build.log"
jt=(//selftest/scratch_perf_judge:flat_p_perf //selftest/scratch_perf_judge:bsearch_p_perf //selftest/scratch_perf_judge:lin_p_perf
    //selftest/scratch_perf_judge:nlogn_p_perf //selftest/scratch_perf_judge:quad_p_perf
    //selftest/scratch_perf_judge:flat_mutants '//selftest/scratch_perf_judge:flat_mutants[perf]')
"${B[@]}" build --target-platforms "$PLAT" "${jt[@]}" --show-output 2>&1 | sed 's/\x1b\[[0-9;]*m//g' > "$jlog"
[ "${PIPESTATUS[0]}" -eq 0 ] || fail "judge fixtures: build failed" "$jlog"
mkdir -p "$out/judge" "$out/mut/r" "$out/mut/p"
for n in flat bsearch lin nlogn quad; do
  p="$(awk -v t="scratch_perf_judge:${n}_p_perf" 'index($1, t) && /buck-out/ {print $2}' "$jlog" | tail -1)"
  [ -f "$p" ] || fail "judge fixtures: no perf.jsonl for $n" "$jlog"
  cp "$p" "$out/judge/$n.jsonl"
done
p="$(awk 'index($1, "scratch_perf_judge:flat_mutants ") == 0 && index($1, "scratch_perf_judge:flat_mutants") && !index($1, "[perf]") && /buck-out/ {print $2}' "$jlog" | tail -1)"
[ -f "$p" ] || fail "judge fixtures: no mutants report" "$jlog"
cp "$p" "$out/mut/r/flat.json"
p="$(awk 'index($1, "flat_mutants[perf]") && /buck-out/ {print $2}' "$jlog" | tail -1)"
[ -f "$p" ] || fail "judge fixtures: no perf evidence" "$jlog"
cp "$p" "$out/mut/p/flat.json"

# -- 1. the class matrix --------------------------------------------------------------------------------
# One policy with each fixture against each class. A target leaves exactly the classes below its own.
matrix() {
  mkdir "$out/matrix" "$out/matrix/records"
  printf 'id = "selftest"\nallowed = ["**"]\n' > "$out/matrix/task.toml"
  echo '[module."//selftest:matrix"]' > "$out/matrix/policy.toml"
  classes=("O(1)" "O(log n)" "O(n)" "O(n log n)")
  expected=() plan='{}'
  for entry in flat:0 bsearch:1 lin:2 nlogn:3 quad:4; do
    n="${entry%:*}"
    cp "$out/judge/$n.jsonl" "$out/matrix/records/$n.jsonl"
    jq -s -c 'map(select(has("probe") | not))' "$out/judge/$n.jsonl" > "$out/matrix/$n.json" && tool holds 'length == 2 and all(.status == "ok" and (.n | number) >= 1)' "$out/matrix/$n.json" ||
      fail "judge fixtures: records of $n" "$out/judge/$n.jsonl"
    for i in 0 1 2 3; do
      printf '[module."//selftest:matrix".perf.%s_%s]\nclass = "%s"\nsizes = [%s]\nseed = 1\nsrcs = { "x.c" = "int x;" }\n' "$n" "$i" "${classes[$i]}" \
        "$(jq -s -r 'map(select(has("probe") | not) | .n) | join(", ")' "$out/judge/$n.jsonl")" >> "$out/matrix/policy.toml"
      plan="$(jq -c --arg label "//gate-perf:${n}_${i}_perf" --arg file "$n.jsonl" '.[$label] = $file' <<< "$plan")"
      [ "$i" -ge "${entry#*:}" ] || expected+=("perf-class-exceeded //gate-perf:${n}_${i}_perf ${classes[$i]}")
    done
  done
  jq -c '{outputs: .}' <<< "$plan" > "$out/matrix/plan.json"
  echo '{"gate": "perf", "inputs": {"perf": null, "plan": "plan.json", "policy": "policy.toml", "results": "records", "task": "task.toml"}, "schema": 1}' > "$out/matrix/manifest.json"
  gate/rigor judge perf --inputs "$out/matrix/manifest.json" --root "$out/matrix" --out "$out/matrix/result.json" > "$out/matrix/log" 2>&1
  code=$?
  [ "$code" = 1 ] || fail "judge perf exited $code, not 1" "$out/matrix/log"
  # a target may leave a class with both of its counters
  jq -c '.findings |= unique_by([.rule, .severity, .target, .class])' "$out/matrix/result.json" > "$out/matrix/once.json"
  tool errors '.rule + " " + .target + " " + .class' "$out/matrix/once.json" "${expected[@]}" || fail "the matrix of classes" "$out/matrix/log"
  tool holds '.metadata.targets | length == 20 and all(.[]; (.records | length) == 2)' "$out/matrix/result.json" || fail "the judge did not read 20 targets"
  echo "perf judge: counts of the two sizes"
  jq -s -r '.[] | [.[0].name, (.[].instructions), "libc", (.[].libc_bytes)] | "  " + (map(tostring) | join(" "))' "$out"/matrix/{flat,bsearch,lin,nlogn,quad}.json
  echo "perf judge: ok (5 fixtures x 4 classes: each is inside exactly the classes at or above its own)"
}
for entry in flat bsearch lin nlogn quad; do
  jq -s -c 'map(select(has("probe") | not))' "$out/judge/$entry.jsonl" > "$out/judge/$entry.json" &&
    tool holds 'length == 2 and all(.counter == "perf_event_open" and (.instructions | number) > 0)' "$out/judge/$entry.json" ||
    fail "judge fixtures: no instruction count for $entry; this selftest needs a worker with a counter" "$out/judge/$entry.jsonl"
done
matrix

# -- 2. perf kills ----------------------------------------------------------------------------------------
M="//selftest/scratch_perf_judge:flat_mutants"
printf '[module."%s"]\n[module."%s".perf."//selftest/scratch_perf_judge:flat_p_perf"]\nclass = "O(1)"\n' "$M" "$M" > "$out/mut/policy.toml"
printf '[module."%s"]\n' "$M" > "$out/mut/policy-noperf.toml"
mkdir -p "$out/mut/nop"
gate/rigor mutants --results "$out/mut/r" --policy "$out/mut/policy.toml" --perf-results "$out/mut/p" --out "$out/mut/with.json" > "$out/mut/with.log" 2>&1
gate/rigor mutants --results "$out/mut/r" --policy "$out/mut/policy-noperf.toml" --out "$out/mut/without.json" > "$out/mut/without.log" 2>&1
kills() { tool holds --arg label "$M" ". as [\$perf, \$plain] | \$perf.metadata.modules[\$label] as \$a | \$plain.metadata.modules[\$label] as \$b
  | \$a.verdicts as \$with | \$b.verdicts as \$without | $2" "$out/mut/with.json" "$out/mut/without.json" || fail "perf kills: $1" "$out/mut/with.log"; }
kills "perf findings" '[$perf.findings | list[] | select((.rule | startswith("perf-")) and need("severity") == "error")] == []'
kills "a policy without perf grew a perf summary" '($b | type) == "object" and ($b | has("perf") | not)'
kills "killed-perf counts" '$without["killed-perf"] == 0 and $with["killed-perf"] >= 1'
kills "survivors and killed-perf are not the survivors without perf" '($with.survived | number) + ($with["killed-perf"] | number) == ($without.survived | number)'
kills "functional verdicts changed by the perf evidence" '($with["killed-assert"] | number) == $without["killed-assert"] and ($with["killed-crash"] | number) == $without["killed-crash"]'
# the mutant that replaces the hash by `return 0` is one of them, and its counts are linear
kills "the mutant that replaces the hash by return 0" '[$b.survivors[] | select(need("replacement") == "{ (void)key; (void)mask; return 0; }").id] as $ids | ($ids | length) == 1
    and ([$a.perf.killed[] | select(.id == $ids[0])] | length == 1 and .[0].counter == "instructions" and (.[0].count2 | number) >= 3 * (.[0].count1 | number))'
kills "a killed mutant or a survivor without its data" '($a.perf.killed | list | all([need("id", "at", "counter", "count1", "count2", "ratio", "class", "limit")] | all(. != null)))
    and ($a.survivors | all(need("id") | type == "string"))'
kills "the survivor list does not match the count" '($a.survivors | list | length) == $with.survived'
jq -r --arg label "$M" '.metadata.modules[$label] | "perf kills: \(.verdicts["killed-perf"]) killed-perf (counted as killed), \(.verdicts.survived) still survive; \(.perf.candidates) perf candidates",
  (.perf.killed[] | "  killed-perf \(.id) \(.at): \(.counter) \(.count1) -> \(.count2) (ratio \(.ratio), class \(.class) allows \(.limit))")' "$out/mut/with.json"
echo "perf kills selftest: ok"
