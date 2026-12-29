#!/usr/bin/env bash
# Self-test of promise-weaker in a grade (#873, #871): a small product with one proved promise on a module
# function in core.c. Grades its next commits: unchanged (PASS), a kept change by a promise-author (FAIL contract,
# promise-weaker PASS), a weaker one (FAIL with promise-weakened), a promise whose proof is violated (FAIL with
# promise-not-proved), and implementer changes of core.c only that break the promise (FAIL with the function and
# input) or keep it (PASS).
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

mkdir -p "$work/inputs"
cp -r selftest/grade_product/. "$repo/"
cp products/selftest/product.toml products/selftest/policy.toml products/selftest/expected-tests.json "$work/inputs/"
sed -i 's|^\[module."//util:core_test"\]$|[module."//core/promises:promise"]\nallow = ["memset"]\nexports = ["main"]\n\n[module."//util:core_test"]|' "$work/inputs/policy.toml"
printf '{"ids": ["core/add", "core/sign", "core_promises/add", "util/ramp", "util/sum", "utilcore/pair"]}\n' > "$work/inputs/expected-tests.json"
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
EOF
nonce="$(date +%s%N)-$$"
promise_base > "$repo/core/promises/promise.c"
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

head_from() { # head_from NAME: a commit on top of base with one edit of NAME
  local name="$1"
  git -C "$repo" checkout -q -f -B "case-$name" "$base"
  git -C "$repo" clean -q -fdx
  case "$name" in
    unchanged) printf '\n/* unchanged promise */\n' >> "$repo/core/core.c" ;;
    source_breaks) sed -i 's|int32_t core_add(int32_t a, int32_t b) { return a + b; }|int32_t core_add(int32_t a, int32_t b) { return a + b + 1; }|' "$repo/core/core.c" ;;
    source_hides) sed -i 's|int32_t core_add(int32_t a, int32_t b) { return a + b; }|#ifdef __OPTIMIZE__\nint32_t core_add(int32_t a, int32_t b) { return a + b + 1; }\n#else\nint32_t core_add(int32_t a, int32_t b) { return a + b; }\n#endif|' "$repo/core/core.c" ;;
    source_keeps) sed -i 's|int32_t core_add(int32_t a, int32_t b) { return a + b; }|int32_t core_add(int32_t a, int32_t b) { int32_t total = a + b; return total; }|' "$repo/core/core.c" ;;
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
    macro_header)
      printf '%s\n' '#ifndef SELFTEST_BRANCH_H' '#define SELFTEST_BRANCH_H' '#ifdef CTEST_PROMISE_PROVE' '#define SELFTEST_LIMIT 100' '#else' '#define SELFTEST_LIMIT 90' '#endif' '#endif' > "$repo/core/promises/selftest_branch.h"
      sed -i 's|#include <stdint.h>|#include <stdint.h>\n#include "selftest_branch.h"|' "$repo/core/promises/promise.c"
      sed -i 's|return given->left >= 0 && given->left <= 100 && given->right >= 0 && given->right <= 100;|return given->left >= 0 \&\& given->left <= SELFTEST_LIMIT \&\& given->right >= 0 \&\& given->right <= SELFTEST_LIMIT;|' "$repo/core/promises/promise.c" ;;
  esac
  git -C "$repo" add -A
  git -C "$repo" commit -q -m "$name"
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
  if [ "$author" = true ]; then
    tool holds 'any(.findings[]; .rule == "promise-strength-unchecked" and .severity == "error")' "$work/$name/results/contract.json" ||
      fail "$name: contract passed a promise-author change"
  fi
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
echo "[$step] implementer changes only core.c and keeps the promise (PASS)"
run_case source_keeps task-impl.toml ''
tool holds 'any(.findings[]; .rule == "promise-proved" and .word == "proved")' "$work/source_keeps/results/promise-weaker.json" ||
  fail "source_keeps: no promise-proved: $(cat "$work/source_keeps/results/promise-weaker.json")"

step=$((step + 1))
echo "[$step] kept change by a promise-author (FAIL contract, promise-weaker PASS)"
run_case kept task-promise.toml ''
tool holds 'any(.findings[]; .rule == "promise-kept") and any(.findings[]; .rule == "promise-proved" and .word == "proved")' \
  "$work/kept/results/promise-weaker.json" || fail "kept: $(cat "$work/kept/results/promise-weaker.json")"

step=$((step + 1))
echo "[$step] weaker promise (FAIL with promise-weakened)"
run_case weaker task-promise.toml promise-weakened

step=$((step + 1))
echo "[$step] violated proof (FAIL with promise-not-proved)"
run_case violated task-promise.toml promise-not-proved violated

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
