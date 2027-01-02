#!/usr/bin/env bash
# Self-test of promise-weaker and promise strength in a grade (#873, #871, #872): a small product with a proved promise on a
# function of core.c and a strong promise judged on a witness. Grades its next commits: changes of the promise by a
# promise-author, changes of core.c by an implementer that break or keep the promise, and strong, weak and missing
# promises and witnesses in the role promise-author. Then callers of the promised function (#874): with a value the promise does not allow, directly and
# through a helper, with a guard, within what the caller's own promise requires, the same with a use of that caller in another module that nothing
# shows or that a shared object, a WebAssembly module or an Android object hands to code outside, and below the module that the promise stands on.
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
# a program of the product links util, so neither library is there for somebody else
printf '#include "rt/platform.h"\n#include "util/util.h"\n\n#include <stddef.h>\n\nint main(void) { return util_sum(NULL, 0U) == 0 ? 0 : 1; }\n' > "$repo/util/total.c"
sed -i 's|"c_library", "c_test"|"c_binary", "c_library", "c_test"|' "$repo/util/BUCK"
printf '\nc_binary(name = "total", srcs = ["total.c"], deps = [":util", "gate//rt:require"])\n' >> "$repo/util/BUCK"
printf '\n[module."//util:total"]\nallow = []\nexports = ["main"]\n' >> "$work/inputs/policy.toml"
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

event_module() { # event_module DIR: a module whose glue the build writes; counter.c needs the glue header, price.c does not, and each calls core_add unguarded
  mkdir -p "$1"
  for file in counter.c counter.h ev.h shop.c shop.h; do
    sed 's|selftest/scratch_events|util/events|g; s|SELFTEST_SCRATCH_EVENTS|UTIL_EVENTS|g' "selftest/event_module_product/$file" > "$1/$file"
  done
  sed '/^c_test(/d; /^c_mutants(/d; s|"c_library", "c_mutants", "c_test"|"c_library"|; s|selftest/scratch_events|util/events|g
    s|srcs = \["counter.c"\],|srcs = ["counter.c", "price.c"],\n    deps = ["//core:core"],|; s|headers = \["counter.h"\]|headers = ["counter.h", "price.h"]|' \
    selftest/event_module_product/BUCK.in > "$1/BUCK"
  printf '%s\n' '#ifndef UTIL_EVENTS_PRICE_H' '#define UTIL_EVENTS_PRICE_H' '' '#include <stdint.h>' '' '__attribute__((warn_unused_result))' \
    'int32_t price_next(int32_t price);' '' '#endif' > "$1/price.h"
  printf '%s\n' '#include "core/core.h"' '#include "util/events/price.h"' '' '#if __has_include("util/events/counter_glue.h")' \
    'int32_t price_next(int32_t price) { return core_add(price, 1); }' '#else' 'int32_t price_next(int32_t price) { return price; }' '#endif' > "$1/price.c"
  printf '%s\n' '' '#include "core/core.h"' '' 'int32_t counter_next(int32_t price);' 'int32_t counter_next(int32_t price) { return core_add(price, 2); }' >> "$1/counter.c"
}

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
    source_flavour) sed -i 's|int32_t core_add(int32_t a, int32_t b) { return a + b; }|#ifdef __PIE__\nint32_t core_add(int32_t a, int32_t b) { return a + b; }\n#else\nint32_t core_add(int32_t a, int32_t b) { return a + b + 1; }\n#endif|' "$repo/core/core.c" ;;
    source_refused) sed -i 's|int32_t core_add(int32_t a, int32_t b) { return a + b; }|int32_t core_add(int32_t a, int32_t b) { return a + _Generic(b, int32_t: b, default: 0); }|' "$repo/core/core.c" ;;
    promise_asks) sed -i 's|return got->total == given->left + given->right;|\n#if __has_include("util/util.h")\n    return got->total == given->left + given->right;\n#else\n    return got->total <= given->left + given->right + 1;\n#endif|' "$repo/core/promises/promise.c" ;;
    promise_asks_well) sed -i 's|return got->total == given->left + given->right;|\n#if __has_include("util/util.h")\n    return got->total <= given->left + given->right + 1;\n#else\n    return got->total == given->right + given->left;\n#endif|' "$repo/core/promises/promise.c" ;;
    promise_settled) # the base has promise_asks_well; what stays is the text that a tree with all files has
      sed -i '/^#if __has_include/d; /^#else$/,/^#endif$/d' "$repo/core/promises/promise.c" ;;
    promise_still_asks) printf '\n/* unchanged promise */\n' >> "$repo/core/core.c" ;;
    promise_flavour) sed -i 's|return got->total == given->left + given->right;|\n#ifdef __PIC__\n#if __pie__\n    return got->total == given->right + given->left;\n#endif\n#endif\n    return got->total <= given->left + given->right + 1;|' "$repo/core/promises/promise.c" ;;
    promise_plain) # the base has promise_flavour
      git -C "$repo" show "$plain_base:core/promises/promise.c" > "$repo/core/promises/promise.c" ;;
    other_run) sed -i 's|got->total = core_add(given->left, given->right);|got->total = core_add(given->right, given->left);|' "$repo/core/promises/promise.c" ;;
    caller_lent) # core_sign as in caller_own, and a module above hands it out as a value
      sed -i 's/return 1;/return core_add(value, 1) > value ? 1 : 0;/' "$repo/core/core.c"
      printf '%s\n' '' 'typedef int32_t (*util_sign_t)(int32_t value);' 'util_sign_t util_signer(void);' 'util_sign_t util_signer(void) { return core_sign; }' >> "$repo/util/util.c" ;;
    caller_handed_out) # core_sign as in caller_own, and three files for code outside of the product: two show it, and one shows core_add
      sed -i 's/return 1;/return core_add(value, 1) > value ? 1 : 0;/' "$repo/core/core.c"
      sed -i 's/"c_library", "c_test"/"c_android_so", "c_library", "c_shared", "c_test", "c_wasm"/' "$repo/core/BUCK"
      printf '%s\n' '' 'c_shared(name = "sign_file", deps = [":core"], symbol = "core_sign", max_bytes = 16384, bytes = False)' '' \
        'c_android_so(name = "sign_native", deps = [":core"], exports = ["core_sign"])' '' 'c_wasm(name = "add_web", deps = [":core"], exports = ["core_add"])' >> "$repo/core/BUCK" ;;
    caller_direct | caller_own) sed -i 's/return 1;/return core_add(value, 1) > value ? 1 : 0;/' "$repo/core/core.c" ;;
    caller_flavour) # the guard is there in a program only
      printf '%s\n' '' 'int32_t util_next(int32_t value);' 'int32_t util_next(int32_t value) {' '#ifdef __PIE__' '    value = value < 0 || value > 99 ? 0 : value;' '#endif' '    return core_add(value, 1);' '}' >> "$repo/util/util.c" ;;
    caller_generated) event_module "$repo/util/events" ;;
    caller_below) sed -i 's/{ return a + b; }/{ return core_sign(a) == 2 ? 0 : a + b; }/' "$repo/core/core.c" ;;
    caller_guarded) # the header of the C library must count as one, or its own text makes every caller undecided
      sed -i '1s|^|#include <stdlib.h>\n|;s/return 1;/return value > 100 || core_add(value, 1) > value ? 1 : 0;/' "$repo/core/core.c" ;;
    caller_through | caller_again)
      sed -i 's/core_add(total, values\[i\])/util_next(total, values[i])/; s/^int32_t util_sum(/static int32_t util_next(int32_t total, int32_t value) { return core_add(total, value); }\n\n&/' "$repo/util/util.c"
      [ "$name" != caller_again ] || sed -i 's/{ return core_add(total, value); }/{ int32_t next_'"${nonce//-/_}"' = core_add(total, value); return next_'"${nonce//-/_}"'; }/' "$repo/util/util.c" ;;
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
tool holds '.status == "PASS" and .metadata.calls == 1 and .metadata.undecided == 1 and .metadata["undecided-reasons"] == {"caller-input": 1}
  and any(.findings[]; .rule == "caller-undecided" and .severity == "info" and .module == "//util:util" and .caller == "util_sum" and .function == "core_add")' \
  "$work/unchanged/results/promise-callers.json" || fail "unchanged: the undecided call is not counted: $(cat "$work/unchanged/results/promise-callers.json")"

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
echo "[$step] implementer shows a shared object another text (FAIL with promise-refused and the line)"
run_case source_flavour task-impl.toml promise-refused
tool holds 'any(.findings[]; .rule == "promise-refused" and .source == "core/core.c" and .line == 4 and (.reason | contains("shared object")) and (.instead | contains("__PIE__")))' "$work/source_flavour/results/promise-weaker.json" ||
  fail "source_flavour: $(cat "$work/source_flavour/results/promise-weaker.json")"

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
echo "[$step] the promise of the base asked which files there are, and the one of the head does not (FAIL: promise-undecided)"
plain_base="$base"
base="$(head_from promise_asks_well)"
run_case promise_settled task-promise.toml promise-undecided
tool holds 'any(.findings[]; .rule == "promise-undecided" and .severity == "error" and (.reason | contains("depends on the place where it is read")))
  and ([.findings[] | select(.rule == "promise-kept" and .function == "core_add")] == [])' "$work/promise_settled/results/promise-weaker.json" ||
  fail "promise_settled: $(cat "$work/promise_settled/results/promise-weaker.json")"
base="$plain_base"

step=$((step + 1))
echo "[$step] a promise that says another thing in a shared object (FAIL: promise-undecided and promise-refused)"
run_case promise_flavour task-promise.toml promise-refused
tool holds 'any(.findings[]; .rule == "promise-undecided" and (.reason | contains("shared object")))' "$work/promise_flavour/results/promise-weaker.json" ||
  fail "promise_flavour: $(cat "$work/promise_flavour/results/promise-weaker.json")"

step=$((step + 1))
echo "[$step] the other way round: the promise of the base says another thing in a shared object, the one of the head does not (FAIL: promise-undecided)"
plain_base="$base"
base="$(head_from promise_flavour)"
run_case promise_plain task-promise.toml promise-undecided
tool holds 'any(.findings[]; .rule == "promise-undecided" and .severity == "error" and (.reason | startswith("promise.c:23: ") and contains("shared object")))
  and ([.findings[] | select(.rule == "promise-refused" or .rule == "promise-kept" and .function == "core_add")] == [])' "$work/promise_plain/results/promise-weaker.json" ||
  fail "promise_plain: $(cat "$work/promise_plain/results/promise-weaker.json")"
base="$plain_base"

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

caller_case() { # caller_case NAME STATUS FILTER TITLE: an implementer changes one .c file; what the gate promise-callers says of the callers
  local name="$1" status="$2" filter="$3" head
  step=$((step + 1))
  echo "[$step] $4"
  head="$(head_from "$name")" || fail "$name: no head"
  "${rigor[@]}" grade --product-repo "$repo" --base "$base" --head "$head" --task "$work/task-impl.toml" \
      --product "$work/inputs/product.toml" --work "$work/$name" --out "$work/$name.verdict.json" > "$work/$name.log" 2>&1
  tool holds --arg status "$status" '.core.gates | map(select(.id == "promise-callers" and .status == $status)) | length == 1' "$work/$name.verdict.json" ||
    { tail -n 30 "$work/$name.log" >&2; fail "$name: promise-callers is not $status: $(cat "$work/$name/results/promise-callers.json")"; }
  tool holds "$filter" "$work/$name/results/promise-callers.json" || fail "$name: $(cat "$work/$name/results/promise-callers.json")"
}
checked() { # checked NAME: the modules whose check ran in the grade NAME, and was not taken from the cache
  jq -r '.Event.data.SpanEnd.data.ActionExecution? // empty | select(.name.category == "caller_check" and .execution_kind != 3) | .name.identifier' \
    "$work/$1/commands/later.json-lines"
}

caller_case caller_direct FAIL '[.findings[] | select(.severity == "error") | {rule, module, caller, function, file}]
  == [{rule: "caller-not-shown", module: "//core:core", caller: "core_sign", function: "core_add", file: "core/core.c"}]
  and any(.findings[]; .rule == "caller-not-shown" and (.input | has("left") and has("right")))' \
  'an implementer calls the promised function with a value it does not allow (FAIL with the caller and the input)'
caller_case caller_guarded PASS '.metadata.calls == 2 and .metadata.shown == 1 and .metadata["not-shown"] == 0 and .metadata.undecided == 1' \
  'the same call behind a guard and a header of the C library (PASS, shown)'
caller_case caller_through FAIL '[.findings[] | select(.severity == "error") | {rule, module, caller, function, file}]
  == [{rule: "caller-not-shown", module: "//util:util", caller: "util_next", function: "core_add", file: "util/util.c"}]' \
  'a helper between the caller and the promised function (FAIL with the helper)'
caller_case caller_again FAIL 'any(.findings[]; .rule == "caller-not-shown" and .caller == "util_next")' 'only one of the two modules changes (its check runs, the other comes from the cache)'
[ "$(checked caller_again)" = //util:util ] || fail "caller_again: the checks that ran: $(checked caller_again)"

caller_case caller_flavour PASS '.metadata.calls == 2 and .metadata.shown == 0 and .metadata["undecided-reasons"] == {"construct": 2}' \
  'a guard that only a program has, and a shared object does not (PASS, undecided: nothing in that module is shown)'
caller_case caller_generated FAIL '([.findings[] | select(.severity == "error") | {rule, module, caller, function, file}] | sort_by(.caller)
  == [{rule: "caller-not-shown", module: "//util/events:counter", caller: "counter_next", function: "core_add", file: "util/events/counter.c"},
      {rule: "caller-not-shown", module: "//util/events:counter", caller: "price_next", function: "core_add", file: "util/events/price.c"}])
  and ([.findings[] | select(.rule == "caller-module-unread")] == []) and .metadata["modules-unread"] == null' \
  'bad calls in a module with a generated source: in a source that includes the generated header, and in one that does not (FAIL with both)'

without_own="$base"
git -C "$repo" checkout -q -f -B own-base "$base"
sed -i 's|    srcs = \["strong.c"\],|&\n    prove = True,\n    unwind = 8,|' "$repo/core/promises/BUCK"
git -C "$repo" commit -q -am 'the promise of core_sign is proved' || fail "caller_own: nothing changed"
base="$(git -C "$repo" rev-parse HEAD)"
caller_case caller_own PASS '.metadata.calls == 2 and .metadata.shown == 1 and .metadata["shown-under-own-promise"] == 1 and .metadata["not-shown"] == 0 and .metadata.undecided == 1' \
  'the call without a guard, in a function whose own promise requires a value that fits (PASS, shown)'
caller_case caller_lent PASS '.metadata.shown == 0 and .metadata["undecided-reasons"] == {"caller-input": 1, "construct": 1, "own-promise": 1}
  and any(.findings[]; .rule == "caller-undecided" and .module == "//core:core" and .caller == "core_sign" and .reason == "own-promise")
  and any(.findings[]; .rule == "caller-undecided" and .module == "//util:util" and .function == "core_sign" and .reason == "construct")' \
  'the same, and another module hands that function out as a value: what rests on its promise is not shown (PASS, undecided)'
caller_case caller_handed_out PASS '.metadata.shown == 0 and .metadata["undecided-reasons"] == {"caller-input": 1, "exported": 3, "own-promise": 1}
  and ([.findings[] | select(.reason == "exported") | [.module, .caller, .function]] | sort)
    == [["//core:add_web", null, "core_add"], ["//core:sign_file", null, "core_sign"], ["//core:sign_native", null, "core_sign"]]
  and any(.findings[]; .rule == "caller-undecided" and .caller == "core_sign" and .reason == "own-promise")' \
  'the same, and a shared object, an Android object and a WebAssembly module hand the two functions to code outside (PASS, undecided, a line for each)'

git -C "$repo" checkout -q -f -B below-base "$without_own"
mkdir -p "$repo/util/promises"
git -C "$repo" mv core/promises/strong.c util/promises/below.c
sed -i 's|CTEST_SUITE("strong"|CTEST_SUITE("below"|' "$repo/util/promises/below.c"
sed -i '/^c_promise($/{N;/"strong"/{N;N;N;d}}' "$repo/core/promises/BUCK"
printf 'load("@gate//rules:c.bzl", "c_promise")\n\nc_promise(\n    name = "below",\n    srcs = ["below.c"],\n    deps = ["//core:core", "//util:util"],\n    prove = True,\n    unwind = 8,\n)\n' > "$repo/util/promises/BUCK"
git -C "$repo" add -A
git -C "$repo" commit -q -m 'the promise of core_sign stands on the module above' || fail "caller_below: nothing changed"
base="$(git -C "$repo" rev-parse HEAD)"
caller_case caller_below FAIL '[.findings[] | select(.severity == "error") | {rule, module, reason, why}]
  == [{rule: "caller-result", module: "//util:util", reason: "missing-result", why: "the promise of core_sign belongs to the module that defines it"}]' \
  'a promise on a module above the one that defines its function, whose own callers would not be asked (FAIL, no answer)'
base="$without_own"

stop_case() { # stop_case NAME [WORDS]: a promise without an answer fails an action, which says WORDS, and stops with exit 2
  local name="$1" words="${2:-differs with and without CTEST_PROMISE_PROVE}" head code
  step=$((step + 1))
  echo "[$step] $name: fails the promise actions"
  head="$(head_from "$name")"
  "${rigor[@]}" grade --product-repo "$repo" --base "$base" --head "$head" --task "$work/task-promise.toml" \
      --product "$work/inputs/product.toml" --work "$work/$name" --out "$work/$name.verdict.json" \
      > "$work/$name.log" 2>&1
  code=$?
  [ "$code" = 2 ] || { tail -n 30 "$work/$name.log" >&2; fail "$name: exit $code, want 2"; }
  grep -qF -- "$words" "$work/$name.log" || { tail -n 30 "$work/$name.log" >&2; fail "$name: the log does not say why"; }
  tool holds '.core.overall == "FAIL" and ([.core.gates[] | select(.id == "promise-weaker") | .status] | index("PASS") | not)' \
    "$work/$name.verdict.json" || { tail -n 30 "$work/$name.log" >&2; fail "$name: verdict"; }
}

stop_case macro_prove
stop_case macro_test
stop_case macro_header
stop_case macro_new
# A promise that asks which files there are is an error as the head, also when nobody changes it, so it never becomes a base.
stop_case promise_asks 'asks for the place where the text is read'
stop_case promise_asks_well 'asks for the place where the text is read'
plain_base="$base"
base="$(head_from promise_asks)"
stop_case promise_still_asks 'asks for the place where the text is read'
base="$plain_base"

[ -z "$(find /proc/[0-9]*/cwd -maxdepth 0 -lname "$work/*" 2> /dev/null || true)" ] || fail "a process is still running"
echo "selftest/promise_grade.sh: all $step steps passed"
