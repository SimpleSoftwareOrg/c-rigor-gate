#!/usr/bin/env bash
# Self-test of promise-weaker and promise strength in a grade (#873, #871, #872): a small product with a proved promise on a
# function of core.c and a strong promise judged on a witness. Grades its next commits: changes of the promise by a
# promise-author, changes of core.c by an implementer that break or keep the promise, and strong, weak and missing
# promises and witnesses in the role promise-author.
# Needs bash, git, jq, ssh-keygen and tools/buck2. Scratch lives under $TMPDIR.
set -uo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$root"
export TMPDIR="${TMPDIR:-/var/tmp}"
work="$(realpath "$(mktemp -d "$TMPDIR/rigor-promise-grade.XXXXXX")")"
repo="$work/repo"
rigor=(gate/rigor)

kill_daemons() {
  local tree
  for tree in "$work"/*/tree "$work"/*/tree-witness; do
    [ -f "$tree/gate/tools/buck2" ] && (cd "$tree" && bash gate/tools/buck2 kill >/dev/null 2>&1)
  done
  return 0
}
cleanup() {
  kill_daemons
  if [ "${RIGOR_GRADE_KEEP:-}" = 1 ]; then echo "kept $work"; else rm -rf "$work" 2>/dev/null || { chmod -R u+w "$work"; rm -rf "$work"; }; fi
}
trap cleanup EXIT

step=0
fail() { echo "FAIL [$step]: $1" >&2; exit 1; }
tool() { bash selftest/tool.sh "$@"; }

export GIT_CONFIG_GLOBAL=/dev/null GIT_CONFIG_NOSYSTEM=1 GIT_TERMINAL_PROMPT=0
export GIT_AUTHOR_NAME=selftest GIT_AUTHOR_EMAIL=selftest@example.invalid
export GIT_COMMITTER_NAME=selftest GIT_COMMITTER_EMAIL=selftest@example.invalid

promise_base() {
  cat <<'EOF'
#include "ctest/promise.h"
#include "core/core.h"

#include <stdint.h>

struct core_add_given {
    int32_t left;
    int32_t right;
};

struct core_add_got {
    int32_t total;
};

static bool core_add_requires(const struct core_add_given *given) {
    return given->left >= 0 && given->left <= 100 && given->right >= 0 && given->right <= 100;
}

static bool core_add_ensures(const struct core_add_given *given, const struct core_add_got *got) {
    return got->total == given->left + given->right;
}

static void core_add_run(const struct core_add_given *given, struct core_add_got *got) {
    got->total = core_add(given->left, given->right);
}

static void core_add_draw(ctest_draw_t *draw, struct core_add_given *given) {
    given->left = (int32_t)ctest_draw_below(draw, 101U);
    given->right = (int32_t)ctest_draw_below(draw, 101U);
}

PROMISE(core_add)

CTEST_SUITE("core_promises", { "add", t_core_add })
EOF
}

strong_base() {
  cat <<'EOF'
#include "ctest/promise.h"
#include "core/core.h"

#include <stdint.h>

struct core_sign_given {
    int32_t value;
};

struct core_sign_got {
    int32_t sign;
};

static bool core_sign_requires(const struct core_sign_given *given) {
    return given->value >= -5 && given->value <= 5;
}

static bool core_sign_ensures(const struct core_sign_given *given, const struct core_sign_got *got) {
    if (given->value < 0) {
        return got->sign == -1;
    }
    if (given->value > 0) {
        return got->sign == 1;
    }
    return got->sign == 0;
}

static void core_sign_run(const struct core_sign_given *given, struct core_sign_got *got) {
    got->sign = core_sign(given->value);
}

static void core_sign_draw(ctest_draw_t *draw, struct core_sign_given *given) {
    given->value = (int32_t)ctest_draw_below(draw, 11U) - 5;
}

PROMISE(core_sign)

CTEST_SUITE("strong", { "core_sign", t_core_sign })
EOF
}

mkdir -p "$work/inputs"
cp -r selftest/grade_product/. "$repo/"
cp products/selftest/product.toml products/selftest/policy.toml products/selftest/expected-tests.json "$work/inputs/"
sed -i 's|^\[module."//util:core_test"\]$|[module."//core/promises:promise"]\nallow = ["memset"]\nexports = ["main"]\n\n[module."//core/promises:strong"]\nallow = ["memset"]\nexports = ["main"]\n\n[module."//util:core_test"]|' "$work/inputs/policy.toml"
printf '{"ids": ["core/add", "core/sign", "core_promises/add", "strong/core_sign", "util/ramp", "util/sum", "utilcore/pair"]}\n' > "$work/inputs/expected-tests.json"
mkdir -p "$repo/core/promises"
cat > "$repo/core/promises/BUCK" <<'EOF'
load("@gate//rules:c.bzl", "c_promise")

c_promise(
    name = "promise",
    srcs = ["promise.c"],
    deps = ["//core:core"],
    prove = True,
    unwind = 8,
)

c_promise(
    name = "strong",
    srcs = ["strong.c"],
    deps = ["//core:core"],
)
EOF
nonce="$(cat /proc/sys/kernel/random/uuid)-$$"
promise_base > "$repo/core/promises/promise.c"
strong_base > "$repo/core/promises/strong.c"
printf '\n/* selftest nonce %s */\n' "$nonce" >> "$repo/core/promises/promise.c"
git -C "$repo" init -q -b main
git -C "$repo" add -A
git -C "$repo" commit -q -m base
base="$(git -C "$repo" rev-parse HEAD)"

cat > "$work/task-impl.toml" <<'EOF'
id = "selftest"
allowed = ["core/**", "util/**", ".buckconfig", "extra/**", "third_party/**"]
EOF
cat > "$work/task-promise.toml" <<'EOF'
id = "selftest"
allowed = ["core/promises/**"]
role = "promise-author"
EOF

make_witness() { # make_witness DIR CORE_TEXT_FILE: a witness bundle for //core:core
  mkdir -p "$1/files/core"
  cp "$2" "$1/files/core/core.c"
  printf 'product = "selftest"\n\n[module."//core:core"]\norigin = "selftest"\nwritten_against = "%s"\n' "$base" > "$1/witness.toml"
}

git -C "$repo" show "$base:core/core.c" > "$work/core_good.c"
sed 's|return -1;|return -2;|' "$work/core_good.c" > "$work/core_broken.c"
make_witness "$work/witness-good" "$work/core_good.c"
make_witness "$work/witness-broken" "$work/core_broken.c"
mkdir -p "$work/witness-missing/files/util"
git -C "$repo" show "$base:util/util.c" > "$work/witness-missing/files/util/util.c"
printf 'product = "selftest"\n\n[module."//util:util"]\norigin = "selftest"\nwritten_against = "%s"\n' "$base" > "$work/witness-missing/witness.toml"

head_from() { # head_from NAME: a commit on top of base with one edit of NAME
  local name="$1"
  git -C "$repo" checkout -q -f -B "case-$name" "$base"
  git -C "$repo" clean -q -fdx
  case "$name" in
    unchanged) printf '\n/* unchanged promise */\n' >> "$repo/core/core.c" ;;
    source_breaks) sed -i 's|int32_t core_add(int32_t a, int32_t b) { return a + b; }|int32_t core_add(int32_t a, int32_t b) { return a + b + 1; }|' "$repo/core/core.c" ;;
    source_hides) sed -i 's|int32_t core_add(int32_t a, int32_t b) { return a + b; }|#ifdef __OPTIMIZE__\nint32_t core_add(int32_t a, int32_t b) { return a + b + 1; }\n#else\nint32_t core_add(int32_t a, int32_t b) { return a + b; }\n#endif|' "$repo/core/core.c" ;;
    source_keeps) sed -i 's|int32_t core_add(int32_t a, int32_t b) { return a + b; }|int32_t core_add(int32_t a, int32_t b) { int32_t total = a + b; return total; }|' "$repo/core/core.c" ;;
    source_asks) # the header maps of the library do not have util/util.h: the text it ships is the wrong one
      sed -i 's|int32_t core_add(int32_t a, int32_t b) { return a + b; }|#if __has_include("util/util.h")\nint32_t core_add(int32_t a, int32_t b) { return a + b; }\n#else\nint32_t core_add(int32_t a, int32_t b) { return a + b + 1; }\n#endif|' "$repo/core/core.c" ;;
    source_refused) sed -i 's|int32_t core_add(int32_t a, int32_t b) { return a + b; }|int32_t core_add(int32_t a, int32_t b) { return a + _Generic(b, int32_t: b, default: 0); }|' "$repo/core/core.c" ;;
    promise_asks) sed -i 's|return got->total == given->left + given->right;|\n#if __has_include("util/util.h")\n    return got->total == given->left + given->right;\n#else\n    return got->total <= given->left + given->right + 1;\n#endif|' "$repo/core/promises/promise.c" ;;
    promise_asks_well) sed -i 's|return got->total == given->left + given->right;|\n#if __has_include("util/util.h")\n    return got->total <= given->left + given->right + 1;\n#else\n    return got->total == given->right + given->left;\n#endif|' "$repo/core/promises/promise.c" ;;
    other_run) sed -i 's|got->total = core_add(given->left, given->right);|got->total = core_add(given->right, given->left);|' "$repo/core/promises/promise.c" ;;
    kept) sed -i 's|return got->total == given->left + given->right;|return given->left >= 0 \&\& given->right >= 0 \&\& given->left <= 100 \&\& given->right <= 100 \&\& got->total == given->left + given->right;|' "$repo/core/promises/promise.c" ;;
    weaker) sed -i 's|return got->total == given->left + given->right;|return got->total <= given->left + given->right + 1;|' "$repo/core/promises/promise.c" ;;
    violated) sed -i 's|got->total = core_add(given->left, given->right);|got->total = core_add(given->left, given->right) + 1;|' "$repo/core/promises/promise.c" ;;
    macro_prove | macro_test)
      sed -i 's|#include <stdint.h>|#include <stdint.h>\n\n#ifdef CTEST_PROMISE_PROVE\n#define SELFTEST_LIMIT 100\n#else\n#define SELFTEST_LIMIT 90\n#endif|' "$repo/core/promises/promise.c"
      sed -i 's|return given->left >= 0 && given->left <= 100 && given->right >= 0 && given->right <= 100;|return given->left >= 0 \&\& given->left <= SELFTEST_LIMIT \&\& given->right >= 0 \&\& given->right <= SELFTEST_LIMIT;|' "$repo/core/promises/promise.c"
      if [ "$name" = macro_test ]; then
        sed -i '/    prove = True,/d;/    unwind = 8,/d' "$repo/core/promises/BUCK"
      fi ;;
    macro_new)
      sed 's|core_add_|core_sum_|g; s|PROMISE(core_add)|PROMISE(core_sum)|; s|"core_promises", { "add"|"core_extra", { "sum"|; s|#include <stdint.h>|#include <stdint.h>\n\n#ifdef CTEST_PROMISE_PROVE\n#define SELFTEST_LIMIT 90\n#else\n#define SELFTEST_LIMIT 100\n#endif|; s|return given->left >= 0 && given->left <= 100 && given->right >= 0 && given->right <= 100;|return given->left >= 0 \&\& given->left <= SELFTEST_LIMIT \&\& given->right >= 0 \&\& given->right <= SELFTEST_LIMIT;|' "$repo/core/promises/promise.c" > "$repo/core/promises/extra.c"
      printf '\nc_promise(\n    name = "extra",\n    srcs = ["extra.c"],\n    deps = ["//core:core"],\n)\n' >> "$repo/core/promises/BUCK" ;;
    macro_header) # the branch is in a header of the module, which the promise includes
      sed -i 's|^#endif$|#ifdef CTEST_PROMISE_PROVE\n#define SELFTEST_LIMIT 100\n#else\n#define SELFTEST_LIMIT 90\n#endif\n\n#endif|' "$repo/core/core.h"
      sed -i 's|return given->left >= 0 && given->left <= 100 && given->right >= 0 && given->right <= 100;|return given->left >= 0 \&\& given->left <= SELFTEST_LIMIT \&\& given->right >= 0 \&\& given->right <= SELFTEST_LIMIT;|' "$repo/core/promises/promise.c" ;;
    strong | witness_breaks | missing_witness)
      sed -i 's|return got->sign == -1;|return got->sign == -1 \&\& given->value < 0;|' "$repo/core/promises/strong.c" ;;
    stub_met)
      sed -i 's|return got->sign == -1;|return got->sign <= 1;|; s|return got->sign == 1;|return got->sign >= -1;|; s|return got->sign == 0;|return got->sign < 2;|' "$repo/core/promises/strong.c" ;;
    survivor)
      sed -i 's|return given->value >= -5 && given->value <= 5;|return given->value != 0 \&\& given->value >= -5 \&\& given->value <= 5;|; s|given->value = (int32_t)ctest_draw_below(draw, 11U) - 5;|given->value = (int32_t)ctest_draw_below(draw, 5U) + 1; if (ctest_draw_below(draw, 2U) == 0U) { given->value = -given->value; }|' "$repo/core/promises/strong.c" ;;
  esac
  git -C "$repo" add -A
  git -C "$repo" commit -q -m "$name" || { echo "$name changes nothing" >&2; return 1; }
  git -C "$repo" rev-parse HEAD
}

run_case() { # run_case NAME TASK EXPECTED_RULE [WORD]
  local name="$1" task="$2" rule="$3" word="${4-}" head code author=false
  [ "$task" != task-promise.toml ] || author=true
  head="$(head_from "$name")"
  "${rigor[@]}" grade --product-repo "$repo" --base "$base" --head "$head" --task "$work/$task" \
      --product "$work/inputs/product.toml" --work "$work/$name" --out "$work/$name.verdict.json" \
      > "$work/$name.log" 2>&1
  code=$?
  if [ -z "$rule" ]; then
    if [ "$author" = true ]; then
      [ "$code" = 1 ] || { tail -n 30 "$work/$name.log" >&2; fail "$name: exit $code, want 1"; }
      tool holds '.core.overall == "FAIL" and (.core.gates | map(select(.id == "promise-weaker" and .status == "PASS")) | length == 1)' "$work/$name.verdict.json" ||
        { tail -n 30 "$work/$name.log" >&2; fail "$name: verdict"; }
    else
      [ "$code" = 0 ] || { tail -n 30 "$work/$name.log" >&2; fail "$name: exit $code"; }
      tool holds '.core.overall == "PASS" and (.core.gates | map(select(.id == "promise-weaker" and .status == "PASS")) | length == 1)' "$work/$name.verdict.json" ||
        { tail -n 30 "$work/$name.log" >&2; fail "$name: promise-weaker did not pass"; }
    fi
    return
  fi
  [ "$code" = 1 ] || { tail -n 30 "$work/$name.log" >&2; fail "$name: exit $code, want 1"; }
  tool holds '.core.overall == "FAIL" and (.core.gates | map(select(.id == "promise-weaker" and .status == "FAIL")) | length == 1)' "$work/$name.verdict.json" || fail "$name: verdict"
  if [ -n "$word" ]; then
    tool holds --arg rule "$rule" --arg word "$word" 'any(.findings[]; .rule == $rule and .severity == "error" and .word == $word)' "$work/$name/results/promise-weaker.json" ||
      fail "$name: no $rule $word: $(cat "$work/$name/results/promise-weaker.json")"
  else
    tool holds --arg rule "$rule" 'any(.findings[]; .rule == $rule and .severity == "error")' "$work/$name/results/promise-weaker.json" ||
      fail "$name: no $rule: $(cat "$work/$name/results/promise-weaker.json")"
  fi
}

step=$((step + 1))
echo "[$step] unchanged promise, impl change (PASS)"
run_case unchanged task-impl.toml ''
tool holds 'any(.findings[]; .rule == "promise-proved" and .word == "proved")' "$work/unchanged/results/promise-weaker.json" ||
  fail "unchanged: no promise-proved: $(cat "$work/unchanged/results/promise-weaker.json")"
tool holds '[.core.assumptions[] | select(.kind == "proof-bound")] == [{"count": 8, "kind": "proof-bound", "name": "core/promises/promise.c:core_add"}]' "$work/unchanged.verdict.json" ||
  fail "unchanged: the verdict does not name the bound of the proof"

step=$((step + 1))
echo "[$step] implementer changes only core.c and breaks the promise (FAIL with the function and input)"
run_case source_breaks task-impl.toml promise-not-proved violated
tool holds 'any(.findings[]; .rule == "promise-not-proved" and .severity == "error" and .word == "violated" and .function == "core_add" and (.given | type == "object") and (.given | has("left")) and (.given | has("right")))' "$work/source_breaks/results/promise-weaker.json" ||
  fail "source_breaks: no promise-not-proved for core_add with its input: $(cat "$work/source_breaks/results/promise-weaker.json")"
tool holds '[.core.assumptions[] | select(.kind == "proof-bound")] == []' "$work/source_breaks.verdict.json" ||
  fail "source_breaks: the verdict names a bound of a proof that failed"

step=$((step + 1))
echo "[$step] implementer shows the shipped build another text (FAIL: the proof reads what is shipped)"
run_case source_hides task-impl.toml promise-not-proved violated

step=$((step + 1))
echo "[$step] implementer asks the build which headers there are (FAIL: the proof has the header maps of the library)"
run_case source_asks task-impl.toml promise-not-proved violated

step=$((step + 1))
echo "[$step] implementer writes what the prover reads as another program (FAIL with promise-refused, the line and the repair)"
run_case source_refused task-impl.toml promise-refused
tool holds 'any(.findings[]; .rule == "promise-refused" and .source == "core/core.c" and .line == 3 and (.reason | contains("_Generic")) and (.instead | length > 0))' "$work/source_refused/results/promise-weaker.json" ||
  fail "source_refused: $(cat "$work/source_refused/results/promise-weaker.json")"

step=$((step + 1))
echo "[$step] implementer changes only core.c and keeps the promise (PASS)"
run_case source_keeps task-impl.toml ''
tool holds 'any(.findings[]; .rule == "promise-proved" and .word == "proved")' "$work/source_keeps/results/promise-weaker.json" ||
  fail "source_keeps: no promise-proved: $(cat "$work/source_keeps/results/promise-weaker.json")"

step=$((step + 1))
echo "[$step] kept change by a promise-author (FAIL without a witness, promise-weaker PASS)"
run_case kept task-promise.toml ''
tool holds 'any(.findings[]; .rule == "promise-kept") and any(.findings[]; .rule == "promise-proved" and .word == "proved")' \
  "$work/kept/results/promise-weaker.json" || fail "kept: $(cat "$work/kept/results/promise-weaker.json")"

step=$((step + 1))
echo "[$step] weaker promise (FAIL with promise-weakened)"
run_case weaker task-promise.toml promise-weakened

step=$((step + 1))
echo "[$step] weaker promise in the text of the release build only (FAIL with promise-weakened)"
run_case promise_asks task-promise.toml promise-weakened

step=$((step + 1))
echo "[$step] kept promise in the text of the release build only (promise-weaker PASS)"
run_case promise_asks_well task-promise.toml ''
tool holds 'any(.findings[]; .rule == "promise-kept")' "$work/promise_asks_well/results/promise-weaker.json" ||
  fail "promise_asks_well: $(cat "$work/promise_asks_well/results/promise-weaker.json")"

step=$((step + 1))
echo "[$step] another text of run (FAIL with promise-weakened, half run)"
run_case other_run task-promise.toml promise-weakened
tool holds 'any(.findings[]; .rule == "promise-weakened" and .half == "run")' "$work/other_run/results/promise-weaker.json" ||
  fail "other_run: $(cat "$work/other_run/results/promise-weaker.json")"

step=$((step + 1))
echo "[$step] violated proof (FAIL with promise-not-proved)"
run_case violated task-promise.toml promise-not-proved violated

author_grade() { # author_grade NAME WITNESS: a promise-author grade of NAME with WITNESS, or none when empty; sets $code
  local name="$1" witness="${2-}" head
  head="$(head_from "$name")"
  local -a words=(grade --product-repo "$repo" --base "$base" --head "$head" --task "$work/task-promise.toml"
      --product "$work/inputs/product.toml" --work "$work/$name" --out "$work/$name.verdict.json")
  [ -z "$witness" ] || words+=(--witness "$witness")
  "${rigor[@]}" "${words[@]}" > "$work/$name.log" 2>&1
  code=$?
}

strength_verdict() { # strength_verdict NAME CODE OVERALL: the grade ended with CODE and OVERALL
  local name="$1" want_code="$2" want_overall="$3"
  [ "$code" = "$want_code" ] || { tail -n 30 "$work/$name.log" >&2; fail "$name: exit $code, want $want_code"; }
  tool holds --arg overall "$want_overall" '.core.overall == $overall' "$work/$name.verdict.json" ||
    { tail -n 30 "$work/$name.log" >&2; fail "$name: overall"; }
}

strength_case() { # strength_case NAME TITLE WITNESS: one promise-author grade with WITNESS
  local name="$1" title="$2" witness="$3"
  step=$((step + 1))
  echo "[$step] $title"
  author_grade "$name" "$witness"
}

strength_case strong 'strong promise-author change on a witness that equals the head (PASS)' "$work/witness-good"
strength_verdict strong 0 PASS
tool holds '.core.gates | map(select(.id == "contract" and .status == "PASS")) | length == 1' "$work/strong.verdict.json" || fail "strong: contract did not pass"
tool holds '.core.gates | map(select(.id == "promise-weaker" and .status == "PASS")) | length == 1' "$work/strong.verdict.json" || fail "strong: promise-weaker did not pass"
tool holds '.core.gates | map(select(.id == "witness-tests" and .status == "PASS")) | length == 1' "$work/strong.verdict.json" || fail "strong: witness-tests did not pass"
tool holds '.core.gates | map(select(.id == "mutants-witness" and .status == "PASS")) | length == 1' "$work/strong.verdict.json" || fail "strong: mutants-witness did not pass"
tool holds 'any(.findings[]; .rule == "promise-kept")' "$work/strong/results/promise-weaker.json" || fail "strong: no promise-kept"
[ -d "$work/strong/tree-witness" ] || fail "strong: no witness tree"
witness_plan="$work/strong.witness-plan.json"
sed 's|^PLAN = ||' "$work/strong/tree-witness/grade/inputs/plan.bzl" | jq fromjson > "$witness_plan" || fail "strong: no plan of the witness tree"
tool holds '.gates | index("witness-tests") != null and index("mutants-witness") != null' "$witness_plan" ||
  fail "strong: the witness tree did not judge the witness gates"
tool holds '.witness.equals_head == true and .witness.judged == ["//core:core"] and .witness.promise_tests == {"//core:core": ["//core/promises:strong"]}' "$witness_plan" || fail "strong: witness plan: $(cat "$witness_plan")"
tool holds '.metadata.promises == 1 and .metadata.judged > 1' "$work/strong/results/mutants-witness.json" || fail "strong: the strength check does not say what it judged"
grep -q 'stop_on = "never"' "$work/strong/tree-witness/grade/product/gate-mutants/BUCK" || fail "strong: witness mutants did not run every test"
grep -q '"//core/promises:strong"' "$work/strong/tree-witness/grade/product/gate-mutants/BUCK" || fail "strong: promise test not mutated"
if grep -q '"//core:core_test"' "$work/strong/tree-witness/grade/product/gate-mutants/BUCK"; then fail "strong: the module's own test was mutated"; fi

strength_case stub_met 'promise met by an empty body (FAIL with promise-met-by-stub)' "$work/witness-good"
strength_verdict stub_met 1 FAIL
tool holds 'any(.findings[]; .rule == "promise-met-by-stub" and .severity == "error")' "$work/stub_met/results/mutants-witness.json" ||
  { tail -n 30 "$work/stub_met.log" >&2; fail "stub_met: no promise-met-by-stub"; }

strength_case survivor 'promise that leaves a mutant alive (FAIL with promise-survived-mutant)' "$work/witness-good"
strength_verdict survivor 1 FAIL
tool holds 'any(.findings[]; .rule == "promise-survived-mutant" and .severity == "error" and (.id | length) > 0)' "$work/survivor/results/mutants-witness.json" ||
  { tail -n 30 "$work/survivor.log" >&2; fail "survivor: no promise-survived-mutant with a mutant id"; }

strength_case witness_breaks 'witness that breaks the promise (FAIL)' "$work/witness-broken"
strength_verdict witness_breaks 1 FAIL
tool holds 'any(.findings[]; .rule == "witness-test-not-pass" and .severity == "error" and .id == "strong/core_sign")' "$work/witness_breaks/results/witness-tests.json" ||
  { tail -n 30 "$work/witness_breaks.log" >&2; fail "witness_breaks: the broken promise is not named"; }

strength_case missing_witness 'witness missing for the changed promise module (FAIL with witness-missing)' "$work/witness-missing"
strength_verdict missing_witness 1 FAIL
tool holds 'any(.findings[]; .rule == "witness-missing" and .severity == "error")' "$work/missing_witness/results/witness-tests.json" ||
  { tail -n 30 "$work/missing_witness.log" >&2; fail "missing_witness: no witness-missing"; }

conv_function() { # conv_function NAME: its text, as a function of a module; the two promised ones have the names of the promises
  sed -n "/^static inline enum conv_status $1(/,/^}/p" rt/conv.h | sed 's/^static inline //; s/conv_size_to_u16(/narrow_size_to_u16(/; s/conv_u64_to_u8(/narrow_u64_to_u8(/'
}

conv_base() { # conv_base: a commit on top of base whose module //conv:conv has checked conversions of rt/conv.h as its own source, with their promises
  local name names=(conv_size_to_u16 conv_u64_to_u8 conv_u64_to_u16)
  git -C "$repo" checkout -q -f -B conv-base "$base"
  mkdir -p "$repo/conv/promises"
  { printf '#ifndef CONV_CONV_H\n#define CONV_CONV_H\n\n#include <stddef.h>\n#include <stdint.h>\n\nenum conv_status { CONV_OK = 0, CONV_RANGE = 1 };\n\n'
    for name in "${names[@]}"; do conv_function "$name" | sed -n '1s/ {$/;/p'; done
    printf '\n#endif\n'; } > "$repo/conv/conv.h"
  { printf '#include "conv/conv.h"\n'; for name in "${names[@]}"; do echo; conv_function "$name"; done; } > "$repo/conv/conv.c"
  printf 'load("@gate//rules:c.bzl", "c_library")\n\nc_library(\n    name = "conv",\n    srcs = ["conv.c"],\n    headers = ["conv.h"],\n    visibility = ["PUBLIC"],\n)\n' > "$repo/conv/BUCK"
  sed 's|"rt/conv.h"|"conv/conv.h"|' selftest/promise/promises/conv_promises.c > "$repo/conv/promises/conv_promises.c"
  printf 'load("@gate//rules:c.bzl", "c_promise")\n\nc_promise(\n    name = "conv_promises",\n    srcs = ["conv_promises.c"],\n    deps = ["//conv:conv"],\n    prove = True,\n    unwind = 4,\n)\n' > "$repo/conv/promises/BUCK"
  git -C "$repo" add -A
  git -C "$repo" commit -q -m 'checked conversions'
  git -C "$repo" rev-parse HEAD
}

step=$((step + 1))
echo "[$step] the promises of rt/conv.h: a stub and every mutant of their functions break them (mutants-witness PASS)"
conv="$(conv_base)" || fail "conv: no base"
mkdir -p "$work/conv-inputs" "$work/witness-conv/files/conv"
sed 's|"core/\*\*"|"core/**", "conv/**"|' "$work/inputs/product.toml" > "$work/conv-inputs/product.toml"
{ cat "$work/inputs/policy.toml"
  printf '\n[module."//conv:conv"]\nimpl = ["conv/conv.c"]\nallow = []\nexports = ["conv_u64_to_u16", "narrow_size_to_u16", "narrow_u64_to_u8"]\n'
  printf '\n[module."//conv/promises:conv_promises"]\nallow = ["memset"]\nexports = ["main"]\n'; } > "$work/conv-inputs/policy.toml"
jq '.ids += ["conv_promises/narrow_size_to_u16", "conv_promises/narrow_u64_to_u8"] | .ids |= sort' "$work/inputs/expected-tests.json" > "$work/conv-inputs/expected-tests.json"
git -C "$repo" show "$conv:conv/conv.c" > "$work/witness-conv/files/conv/conv.c"
printf 'product = "selftest"\n\n[module."//conv:conv"]\norigin = "selftest"\nwritten_against = "%s"\n' "$conv" > "$work/witness-conv/witness.toml"
printf 'id = "selftest"\nallowed = ["conv/promises/**"]\nrole = "promise-author"\n' > "$work/task-conv.toml"
sed -i 's|bool fits = given->value <= UINT16_MAX;|bool fits = given->value < (size_t)UINT16_MAX + 1U;|' "$repo/conv/promises/conv_promises.c"
git -C "$repo" commit -q -am 'the same promise in other words' || fail "conv: nothing changed"
"${rigor[@]}" grade --product-repo "$repo" --base "$conv" --head "$(git -C "$repo" rev-parse HEAD)" --task "$work/task-conv.toml" \
  --product "$work/conv-inputs/product.toml" --witness "$work/witness-conv" --work "$work/conv" --out "$work/conv.verdict.json" > "$work/conv.log" 2>&1
tool holds '.status == "PASS" and .metadata.promises == 2 and .metadata.judged > 4 and .metadata.approvals_used == []' "$work/conv/results/mutants-witness.json" ||
  { tail -n 40 "$work/conv.log" >&2; fail "conv: $(cat "$work/conv/results/mutants-witness.json")"; }

stop_case() { # stop_case NAME: a promise whose test and proof text differ fails an action and stops with exit 2
  local name="$1" head code
  step=$((step + 1))
  echo "[$step] $name: macro branch fails the promise actions"
  head="$(head_from "$name")"
  "${rigor[@]}" grade --product-repo "$repo" --base "$base" --head "$head" --task "$work/task-promise.toml" \
      --product "$work/inputs/product.toml" --work "$work/$name" --out "$work/$name.verdict.json" \
      > "$work/$name.log" 2>&1
  code=$?
  [ "$code" = 2 ] || { tail -n 30 "$work/$name.log" >&2; fail "$name: exit $code, want 2"; }
  grep -qF 'differs with and without CTEST_PROMISE_PROVE' "$work/$name.log" || { tail -n 30 "$work/$name.log" >&2; fail "$name: the log does not say why"; }
  tool holds '.core.overall == "FAIL" and ([.core.gates[] | select(.id == "promise-weaker") | .status] | index("PASS") | not)' \
    "$work/$name.verdict.json" || { tail -n 30 "$work/$name.log" >&2; fail "$name: verdict"; }
}

stop_case macro_prove
stop_case macro_test
stop_case macro_header
stop_case macro_new

[ -z "$(find /proc/[0-9]*/cwd -maxdepth 0 -lname "$work/*" 2> /dev/null || true)" ] || fail "a process is still running"
echo "selftest/promise_grade.sh: all $step steps passed"
