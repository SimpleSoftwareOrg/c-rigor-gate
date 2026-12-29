#!/usr/bin/env bash
# Self-test of promise-weaker in a grade (#873): a small product with one proved promise.
# Grades its next commits: unchanged (PASS), a kept change by a promise-author (FAIL contract, promise-weaker PASS),
# a weaker one (FAIL with promise-weakened), and a promise whose proof is violated (FAIL with promise-not-proved).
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

#include <stdint.h>

static uint32_t bounded_add(uint32_t left, uint32_t right) {
    return left + right;
}

struct bounded_add_given {
    uint32_t left;
    uint32_t right;
};

struct bounded_add_got {
    uint32_t total;
};

static bool bounded_add_requires(const struct bounded_add_given *given) {
    return given->left <= 100U && given->right <= 100U;
}

static bool bounded_add_ensures(const struct bounded_add_given *given, const struct bounded_add_got *got) {
    return got->total == given->left + given->right;
}

static void bounded_add_run(const struct bounded_add_given *given, struct bounded_add_got *got) {
    got->total = bounded_add(given->left, given->right);
}

static void bounded_add_draw(ctest_draw_t *draw, struct bounded_add_given *given) {
    given->left = (uint32_t)ctest_draw_below(draw, 101U);
    given->right = (uint32_t)ctest_draw_below(draw, 101U);
}

PROMISE(bounded_add)

CTEST_SUITE("core_promises", { "add", t_bounded_add })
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
    kept) sed -i 's|return got->total == given->left + given->right;|return given->left <= 100U \&\& given->right <= 100U \&\& got->total == given->left + given->right;|' "$repo/core/promises/promise.c" ;;
    weaker) sed -i 's|return got->total == given->left + given->right;|return got->total <= given->left + given->right + 1U;|' "$repo/core/promises/promise.c" ;;
    violated) sed -i 's|return left + right;|return left + right + 1U;|' "$repo/core/promises/promise.c" ;;
    macro_prove | macro_test)
      sed -i 's|#include <stdint.h>|#include <stdint.h>\n\n#ifdef CTEST_PROMISE_PROVE\n#define SELFTEST_LIMIT 100U\n#else\n#define SELFTEST_LIMIT 90U\n#endif|' "$repo/core/promises/promise.c"
      sed -i 's|return given->left <= 100U && given->right <= 100U;|return given->left <= SELFTEST_LIMIT \&\& given->right <= SELFTEST_LIMIT;|' "$repo/core/promises/promise.c"
      if [ "$name" = macro_test ]; then
        sed -i '/    prove = True,/d;/    unwind = 8,/d' "$repo/core/promises/BUCK"
      fi ;;
    macro_new)
      sed 's|bounded_add|bounded_sum|g; s|"core_promises", { "add"|"core_extra", { "sum"|; s|#include <stdint.h>|#include <stdint.h>\n\n#ifdef CTEST_PROMISE_PROVE\n#define SELFTEST_LIMIT 90U\n#else\n#define SELFTEST_LIMIT 100U\n#endif|; s|return given->left <= 100U && given->right <= 100U;|return given->left <= SELFTEST_LIMIT \&\& given->right <= SELFTEST_LIMIT;|' "$repo/core/promises/promise.c" > "$repo/core/promises/extra.c"
      printf '\nc_promise(\n    name = "extra",\n    srcs = ["extra.c"],\n    deps = ["//core:core"],\n)\n' >> "$repo/core/promises/BUCK" ;;
    macro_header)
      printf '%s\n' '#ifndef SELFTEST_BRANCH_H' '#define SELFTEST_BRANCH_H' '#ifdef CTEST_PROMISE_PROVE' '#define SELFTEST_LIMIT 100U' '#else' '#define SELFTEST_LIMIT 90U' '#endif' '#endif' > "$repo/core/promises/selftest_branch.h"
      sed -i 's|#include <stdint.h>|#include <stdint.h>\n#include "selftest_branch.h"|' "$repo/core/promises/promise.c"
      sed -i 's|return given->left <= 100U && given->right <= 100U;|return given->left <= SELFTEST_LIMIT \&\& given->right <= SELFTEST_LIMIT;|' "$repo/core/promises/promise.c" ;;
  esac
  git -C "$repo" add -A
  git -C "$repo" commit -q -m "$name"
  git -C "$repo" rev-parse HEAD
}

run_case() { # run_case NAME TASK EXPECTED_RULE [WORD]
  local name="$1" task="$2" rule="$3" word="${4-}" head code author=false
  [ "$task" != task-promise.toml ] || author=true
  step=$((step + 1))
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
