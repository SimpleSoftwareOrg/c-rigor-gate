#!/usr/bin/env bash
# Self-test of rules/readings.bzl (docs/promise.md, "Running in a grade"): the way in which a comparison reads a promise. A text that may be another
# one in the release build has no answer: as the head it is an error, and as the base it is marked, and the runner says undecided.
# selftest/promise.sh runs it. Usage: promise_readings.sh CLANG SYSROOT RUNNER CBMC
set -uo pipefail
export LC_ALL=C
cd "$(dirname "${BASH_SOURCE[0]}")/.." || exit 1
clang=$1 sysroot=$2 runner=$3 cbmc=$4
work="$(mktemp -d)"
trap 'rm -rf -- "$work"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }
refuse() { echo "$*" >&2; exit 1; }

# Buck2 drops a backslash before a quote, in a raw text too. This test reads the scripts with sed, so without such a pair both run the same words.
lost=$(awk '{ rest = $0
  while ((at = index(rest, "\"\"\"")) > 0) { if (!raw) { raw = substr(rest, at - 1, 1) == "r" } else { raw = 0; part = part substr(rest, 1, at - 1) }; rest = substr(rest, at + 3) }
  part = part (raw ? rest : ""); gsub(/\\\\/, "", part); if (part ~ /\\["\047]/) print FILENAME ":" FNR; part = "" }' rules/*.bzl rules/*.bxl)
[ -z "$lost" ] || fail "a raw text has a quote behind a backslash, which Buck2 drops: $lost"

shell_of() { # shell_of FILE NAME: the text of a script in a rule
  sed -n "/^$2 = r\"\"\"/,/^\"\"\"/p" "$1" | sed "1s/^$2 = r\"\"\"//; \$d"
}
{ shell_of rules/grade_promises.bzl TEXT_SHELL && shell_of rules/flavours.bzl FLAVOUR_SHELL && shell_of rules/readings.bzl READING_SHELL; } > "$work/shell.sh"
for name in tool_paths flavoured steady_text mark_base hold_head; do
  grep -q "^$name() {" "$work/shell.sh" || fail "$name is not in the scripts of the rules"
done
# shellcheck source=/dev/null
. "$work/shell.sh"

# What _PREPROCESS of rules/grade_promises.bzl sets before.
headers=$work/headers flags=$work/flags.rsp scratch=$work/scratch flavour_dir=$work/scratch cell=graded flavours='-fPIC;'
mkdir -p "$headers/ctest" "$headers/rt" "$scratch"
cp ctest/*.h "$headers/ctest/"
cp rt/*.h "$headers/rt/"
printf '%s\n' -O2 -std=c17 > "$flags"
resources=$("$clang" -print-resource-dir)
why='' where=''

product() { # product NAME: a product with one module and its promise
  root=$work/$1
  mkdir -p "$root/graded/core/promises" "$root/graded/util"
  printf '#ifndef CORE_H\n#define CORE_H\n#include <stdint.h>\nextern uint32_t core_next(uint32_t value);\n#define CORE_SLACK 0U\n#endif\n' > "$root/graded/core/core.h"
  printf 'c_library(\n    name = "core",\n    headers = ["core.h"],\n)\n' > "$root/graded/core/BUCK"
  printf '#define UTIL 1\n' > "$root/graded/util/util.h"
  cat > "$root/graded/core/promises/promise.c" << 'C'
#include "ctest/promise.h"
#include "core/core.h"
#include <stdint.h>
struct core_next_given { uint32_t value; };
struct core_next_got { uint32_t result; };
static bool core_next_requires(const struct core_next_given *given) { return given->value <= 100U; }
static bool core_next_ensures(const struct core_next_given *given, const struct core_next_got *got) {
    return got->result >= given->value + 1U && got->result <= given->value + 1U + CORE_SLACK;
}
static void core_next_run(const struct core_next_given *given, struct core_next_got *got) { got->result = core_next(given->value); }
static void core_next_draw(ctest_draw_t *draw, struct core_next_given *given) { given->value = (uint32_t)ctest_draw_below(draw, 101U); }
PROMISE(core_next)
CTEST_SUITE("core_promises", { "next", t_core_next })
C
}
slack() { # slack NAME TEXT: the header of NAME gets its slack from these lines
  awk -v text="$2" '/^#define CORE_SLACK / { print text; next } { print }' "$work/$1/graded/core/core.h" > "$work/core.h"
  cp "$work/core.h" "$work/$1/graded/core/core.h"
}
reads() { # reads NAME: both texts of its promise, with `why`
  steady_text "$work/$1" core/promises/promise.c "$work/$1.test.i"
  steady_text "$work/$1" core/promises/promise.c "$work/$1.prove.i" -DCTEST_PROMISE_PROVE
  [ -s "$work/$1.prove.i" ] && [ -s "$work/$1.test.i" ] || fail "$1 has no text"
}
depends() { # depends NAME WHERE WORDS: the text depends on its place, and the reason says so
  reads "$1"
  case $why in *"$3"*) ;; *) fail "$1: why is '$why', not '$3'" ;; esac
  [ "$where" = "$2" ] || fail "$1: the place is $where, not $2"
}
compared() { # compared OLD NEW: the verdict and the reason of the runner for the two texts
  rm -f "$work/compared.json"
  "$runner" --compare "$work/$1.prove.i" "$work/$2.prove.i" --test-input "$work/$2.test.i" --cbmc "$cbmc" --cpp "$clang" --sysroot "$sysroot" \
    --old-unwind 8 --new-unwind 8 --out "$work/compared.json" > "$work/compared.log" 2>&1 || [ "$?" = 1 ] || { cat "$work/compared.log" >&2; fail "$1 and $2: no verdict"; }
  jq -r '.promises[0] | "\(.verdict) \(.reason)"' "$work/compared.json"
}

# A promise that includes files of the product and of the system has one text. Its names of files are those of the release build.
product plain
printf 'static const char *const g_core_file = __FILE__;\n' >> "$work/plain/graded/core/core.h"
printf 'static const char *const g_promise_file = __FILE__;\n' >> "$work/plain/graded/core/promises/promise.c"
reads plain
[ -z "$why" ] || fail "plain: $why"
grep -qF 'g_core_file = "graded/core/core.h";' "$work/plain.prove.i" || fail "the name of a header is another one than in the release build"
grep -qF 'g_promise_file = "core/promises/promise.c";' "$work/plain.prove.i" || fail "the name of the promise file is another one than in the release build"
grep -qF '# 1 "core/core.h" 1' "$work/plain.prove.i" || fail "a line marker does not name its file from the root of the product"

# What asks for files, in the promise, in a header, in a skipped branch, in two lines and in pieces.
ask() { product "$1" && slack "$1" "$2" && depends "$1" "# $3 \"core/core.h\"" 'asks for the place where the text is read'; }
ask asks $'#if __has_include("util/util.h")\n#define CORE_SLACK 1U\n#else\n#define CORE_SLACK 0U\n#endif' 5
ask asks_next $'#if __has_include_next("util/util.h")\n#define CORE_SLACK 1U\n#else\n#define CORE_SLACK 0U\n#endif' 5
ask asks_skipped $'#define CORE_SLACK 0U\n#if 0\n#if __has_include("util/util.h")\n#endif\n#endif' 7
ask asks_two_lines $'#define CORE_SLACK 0U\n#if __has_\\\ninclude("util/util.h")\n#endif' 6
ask asks_pieces $'#define CORE_SLACK 0U\n#define CORE_JOIN(a, b) a##b\n#if CORE_JOIN(__has_, include)("util/util.h")\n#endif' 7
ask next_file $'#define CORE_SLACK 0U\n#if 0\n#include_next <stdint.h>\n#endif' 7
ask day $'#define CORE_SLACK (sizeof __DATE__ - 12U)' 5
product asks_itself
printf '#ifdef __has_include\n#endif\n' >> "$work/asks_itself/graded/core/promises/promise.c"
depends asks_itself '# 14 "core/promises/promise.c"' 'core/promises/promise.c:14: __has_include asks'
# Words that only look like them, and the same words in a comment or a text, ask for nothing.
product looks_alike
slack looks_alike $'#define CORE_SLACK 0U /* __has_include */\n#if __has_builtin(__builtin_expect) && __has_attribute(unused)\n#endif\nstatic const char *const g_has = "__has_include";'
reads looks_alike
[ -z "$why" ] || fail "looks_alike: $why"

# A file that another order of the folders would not take, one from outside, and one that the build makes.
product order
printf '#include <stdint.h>\n' > "$work/order/graded/inttypes.h"
printf '#include <inttypes.h>\n' >> "$work/order/graded/core/core.h"
depends order '# 1 "core/promises/promise.c"' 'another order'
product outside
printf '#define CORE_OUTSIDE 1\n' > "$work/outside/outside.h"
printf '#include "../../outside.h"\n' >> "$work/outside/graded/core/core.h"
depends outside '# 1 "core/promises/promise.c"' 'from outside of the product'
product made
printf 'c_enum(\n    name = "kinds",\n    values = {"ONE": 1},\n)\n' >> "$work/made/graded/core/BUCK"
printf '#define KINDS 1\n' > "$work/made/graded/core/kinds.h"
printf '#include "core/kinds.h"\n' >> "$work/made/graded/core/core.h"
depends made '# 1 "core/kinds.h"' 'the build makes'

# The head: its text is the one of the release build, or the action ends.
held() { # held NAME BUILT WORDS: the head NAME is refused with these words; none when it is taken
  local code=0
  reads "$1"
  (hold_head "$work/$1.prove.i" "$work/$2.prove.i" core/promises/promise.c) 2> "$work/held.log" || code=$?
  if [ -z "$3" ]; then [ "$code" = 0 ] || fail "$1: refused: $(cat "$work/held.log")"; return; fi
  [ "$code" = 1 ] && grep -qF -- "$3" "$work/held.log" || fail "$1: exit $code, and the log says: $(cat "$work/held.log")"
}
product strong
product weak
slack weak '#define CORE_SLACK 1U'
reads weak
reads strong
cp "$work/strong.prove.i" "$work/built.prove.i"
held strong built ''
held weak built 'another text than the release build: `    return got->result >= given->value + 1U && got->result <= given->value + 1U + 1U;` in the comparison, and `    return got->result >= given->value + 1U && got->result <= given->value + 1U + 0U;` in the build'
held asks asks 'core/core.h:5: __has_include asks'
: > "$work/none.prove.i"
held strong none ''
[ ! -e "$work/strong.prove.i" ] || fail "a promise without a text of the release build is compared"
reads strong
: > "$work/strong.prove.i"
(hold_head "$work/strong.prove.i" "$work/built.prove.i" core/promises/promise.c) 2> "$work/held.log" && fail "a head that only the build can read is compared"

# The base: one that depends on its place has no verdict, whatever the head says, and also when nothing changes.
base() { # base NAME: its text, marked like a base
  reads "$1"
  mark_base "$work/$1.prove.i"
}
base strong
head -n 1 "$work/strong.prove.i" | grep -q '^#pragma' && fail "a plain base is marked"
[ "$(compared strong strong)" = 'kept null' ] || fail "a plain promise is not kept: $(compared strong strong)"
case "$(compared strong weak)" in 'weakened '*) ;; *) fail "a weaker promise is not seen: $(compared strong weak)" ;; esac
cp "$work/asks.prove.i" "$work/asks_head.prove.i"
cp "$work/asks.test.i" "$work/asks_head.test.i"
base asks
for head in strong weak asks_head; do
  case "$(compared asks "$head")" in
    'undecided core.h:5: the text depends on the place where it is read'*) ;;
    *) fail "a base that asks for files and $head: $(compared asks "$head")" ;;
  esac
done
echo "selftest/promise_readings.sh: all checks passed"
