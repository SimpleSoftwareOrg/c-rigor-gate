#!/usr/bin/env bash
# Self-test that an unchanged canary takes its judges from the action cache, and that a change to the canary or to a judge does not (#779).
# canary/one makes a canary's commits with a fixed author and date, so the same canary has the same base and head in every run.
#   (a) the canary graded twice: the same commits, the same digest of every judge action and the same verdict core both times, and the
#       second grade takes every judge from the cache;
#   (b) a copy of the canary whose edit adds a comment that is new every run: other commits, and the contract judge runs;
#   (c) the canary with a scratch copy of the gate commit whose contract judge has a change in its program that is new every run (a message
#       on a path no canary takes): the same commits as (a), and the contract judge runs.
# Each grade must also be what the canary's expect.json says. Needs bash, git, jq, prove and tools/buck2. Scratch lives under $TMPDIR
# (default /var/tmp), removed on exit (RIGOR_GRADE_KEEP=1 keeps it).
set -uo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$root"
export TMPDIR="${TMPDIR:-/var/tmp}"
work="$(mktemp -d "$TMPDIR/rigor-ccache.XXXXXX")"
id=secret-bearer-token

cleanup() {
  if [ "${RIGOR_GRADE_KEEP:-}" = 1 ]; then echo "kept $work"; else rm -rf "$work" 2> /dev/null || { chmod -R u+w "$work"; rm -rf "$work"; }; fi
}
trap cleanup EXIT
fail() { echo "FAIL: $1" >&2; exit 1; }
tool() { bash selftest/tool.sh "$@"; }
salt() { echo "$$-$RANDOM-$(cat /proc/sys/kernel/random/uuid)"; }

graded() { # graded NAME GATE PACK: the canary of the pack directory PACK graded with the gate checkout GATE, kept as $work/NAME
  mkdir "$work/$1.tmp"
  TMPDIR="$work/$1.tmp" GATE="$2" "$2/selftest/canary/pack" --jobs 1 --keep --root "$3" --only "$id" > "$work/$1.log" 2>&1 ||
    { tail -n 30 "$work/$1.log" >&2; fail "$1: the canary did not grade as expected"; }
  mv "$work/$1.tmp"/rigor-canaries.* "$work/$1" || fail "$1: not one kept pack"
  (cd "$root" && tool ran "$work/$1/$id/grade/tree" judge) > "$work/$1.judges" 2>> "$work/$1.log" || fail "$1: which judges ran?"
  echo "  graded $1: $(jq -r '[.[][0] | tostring] | group_by(.) | map("\(.[0]) \(length)") | join(", ")' "$work/$1.judges") judges"
}

ran_contract() { # ran_contract NAME: the contract judge of the grade NAME ran, and did not come from the cache
  tool holds '[to_entries[] | select(.key | test("\\bcontract\\b"))] | length == 1 and (.[0].value[0] | text) != "Cache"' "$work/$1.judges"
}

core() { jq -r .core_sha256 "$work/$1/$id/verdict.json"; }

echo "[a] $id graded twice"
graded a1 "$root" canaries
graded a2 "$root" canaries
cmp -s "$work/a1/$id/commits" "$work/a2/$id/commits" || fail "(a) the canary's commits differ between two runs"
tool holds '. as [$first, $again] | ($again | length) > 0 and ($first | keys) == ($again | keys) and ($first | map_values(.[1])) == ($again | map_values(.[1]))
  and ([$again[][0] | text] | unique) == ["Cache"]' "$work/a1.judges" "$work/a2.judges" ||
  fail "(a) a judge of the repeat grade did not come from the cache, or its digest differs"
[ "$(core a1)" = "$(core a2)" ] || fail "(a) the two verdict cores differ"
echo "  the same commits, $(jq length "$work/a2.judges") judges from the cache with the same digests, the same core_sha256"

echo "[b] a copy of $id whose edit adds a comment"
mkdir "$work/pack"
cp -R "canaries/$id" "canaries/weak-test" "$work/pack/" # pack wants its daily uncached canary there, which --only leaves out
rm -f "$work/pack/$id/control"
printf "printf '/* canary_cache %s */\\\\n' >> util/util.c\n" "$(salt)" >> "$work/pack/$id/edit.sh"
graded b "$root" "$work/pack"
cmp -s "$work/a1/$id/commits" "$work/b/$id/commits" && fail "(b) the changed canary has the same commits"
ran_contract b || fail "(b) the contract judge of the changed canary came from the cache"
echo "  other commits, and the contract judge ran"

echo "[c] $id with a gate whose contract judge has a planted change"
gate="$work/gate"
{ git init -q -b canary-cache "$gate" && git -C "$gate" fetch -q --no-tags "$root" HEAD && git -C "$gate" reset -q --hard FETCH_HEAD; } ||
  fail "(c) copy of the gate commit"
sed -i "s/\"gitfacts.json: \"/\"gitfacts.json ($(salt)): \"/" "$gate/native/src/contract_judge.c"
git -C "$gate" diff --quiet && fail "(c) the plant changed nothing"
git -C "$gate" -c user.name=selftest -c user.email=selftest@example.invalid commit -q -am "selftest: a planted change to the contract judge" ||
  fail "(c) commit of the plant"
graded c "$gate" canaries
cmp -s "$work/a1/$id/commits" "$work/c/$id/commits" || fail "(c) the canary's commits differ from (a)"
ran_contract c || fail "(c) the contract judge came from the cache after a change to its program"
echo "  the same commits as (a), and the contract judge ran"
echo "selftest/canary_cache.sh: all checks passed"
