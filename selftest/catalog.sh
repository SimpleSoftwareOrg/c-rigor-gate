#!/usr/bin/env bash
# Self-test of c_catalog_unit (rules/catalog_lock.bzl): the scan of a catalog reads the units of its target and of the libraries it
# depends on, in the release and san modes, and the check files compile in both; a unit the target does not depend on is never read;
# a source the target does not compile is refused. Then of tools/catalogs.sh, the same judgement without Buck2, on a product of its own with
# the gate's programs and its pinned clang and sysroot. Needs bash, git, jq and tools/buck2.
set -uo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$root"
B=(tools/buck2)
PLAT=toolchains//:linux_
scratch="selftest/scratch_catalog"
pkg="//selftest/scratch_catalog"
out="$(mktemp -d)"
cleanup() { rm -rf "$scratch" "$out"; }
trap cleanup EXIT

step=0
fail() { echo "FAIL [$step]: $1" >&2; [ -n "${2:-}" ] && { echo "---- output ----" >&2; tail -n 40 "$2" >&2; }; exit 1; }
begin() { step=$((step + 1)); echo "[$step] $1"; CUR="$1"; }
run() { local log="$1"; shift; "${B[@]}" "$@" 2>&1 | sed 's/\x1b\[[0-9;]*m//g' > "$log"; return "${PIPESTATUS[0]}"; }
built() { # built MODE NAME: the scan and the confirm result of the catalog NAME in MODE, as $out/MODE-NAME.scan and .confirm
  local part log=$out/$1-$2.log
  for part in scan confirm; do
    run "$log" build --target-platforms "$PLAT$1" "$pkg:$2[$part]" --out "$out/$1-$2.$part" || fail "$CUR: $2 in $1 did not build" "$log"
  done
  [ -s "$out/$1-$2.scan" ] && [ -s "$out/$1-$2.confirm" ] || fail "$CUR: $2 in $1 has no outputs" "$log"
}

rm -rf "$scratch"
mkdir -p "$scratch"
cp selftest/catalog_product/*.c selftest/catalog_product/*.h "$scratch/"
cp selftest/catalog_product/BUCK.in "$scratch/BUCK"

begin "a catalog whose library catalog is in a library it depends on: scanned whole, confirmed in release and san"
for mode in release san; do
  built "$mode" shop.orders
  jq -e '.findings == [] and .length == 1 and (.head | type) == "string" and [.entries[].name] == ["orders.placed"]' \
    "$out/$mode-shop.orders.scan" > /dev/null || fail "$CUR: the $mode scan: $(cat "$out/$mode-shop.orders.scan")"
  jq -e '. == {"schema": 1, "compiled": true, "message": null}' "$out/$mode-shop.orders.confirm" > /dev/null ||
    fail "$CUR: the $mode compile: $(cat "$out/$mode-shop.orders.confirm")"
done
cmp -s "$out/release-shop.orders.scan" "$out/san-shop.orders.scan" || fail "$CUR: the scans of the two modes differ"

begin "an entry of a library the target does not depend on is not found"
built release shop.lonely
jq -e '.head == null and any(.findings[]; .rule == "symbol-not-found")' "$out/release-shop.lonely.scan" > /dev/null ||
  fail "$CUR: the scan read a unit the target does not link: $(cat "$out/release-shop.lonely.scan")"

begin "a source the target does not compile is refused"
log="$out/wrong.log"
if run "$log" build --target-platforms "${PLAT}release" "$pkg:shop.wrong"; then fail "$CUR: shop.wrong built" "$log"; fi
grep -qF "does not compile selftest/scratch_catalog/base.c" "$log" || fail "$CUR: refused for another reason" "$log"

begin "tools/catalogs.sh lock prints the lock of a catalog, that of its library first, and writes no file"
run "$out/programs.log" build //native:programs toolchains//:llvm toolchains//:sysroot --show-full-output || fail "$CUR: no programs" "$out/programs.log"
output() { awk -v target="$1" 'substr($1, length($1) - length(target) + 1) == target { print $2 }' "$out/programs.log"; }
export RIGOR_GATE_DIR="$root" RIGOR_PROGRAMS RIGOR_CLANG RIGOR_SYSROOT
RIGOR_PROGRAMS=$(output //native:programs) RIGOR_CLANG=$(output toolchains//:llvm)/bin/clang-19 RIGOR_SYSROOT=$(output toolchains//:sysroot)
product="$out/product" base=lib/mod/base/catalog orders=systems/shop/orders/catalog
mkdir -p "$product/$base" "$product/$orders" "$product/tools/play"
for file in ev.h base.h base.c; do sed "s,selftest/scratch_catalog/,$base/," "selftest/catalog_product/$file" > "$product/$base/$file"; done
sed "s,selftest/scratch_catalog/,$base/," selftest/catalog_product/shop.c > "$product/$orders/orders.c"
rule='load("@gate//rules:c.bzl", "c_library")'
printf '%s\n\nc_library(name = "catalog", srcs = ["base.c"], headers = ["ev.h", "base.h"])\n' "$rule" > "$product/$base/BUCK"
printf '%s\n\nc_library(name = "catalog", srcs = ["orders.c"], deps = ["//%s:catalog"])\n' "$rule" "$base" > "$product/$orders/BUCK"
printf 'lock 1 base library\n' > "$product/$base/base.lock"
printf 'lock 1 shop.orders 1\n' > "$product/$orders/orders.lock"
printf '[systems]\n"systems/shop" = "shop"\n' > "$product/names.toml"
in_git() { git -C "$product" -c user.name=selftest -c user.email=selftest@localhost "$@" > /dev/null; }
in_git init -q
in_git add -A
catalogs() { (cd "$product" && "$root/tools/catalogs.sh" "$@" --names names.toml) > "$out/said" 2> "$out/errors"; echo $? > "$out/code"; }
ends() { [ "$(cat "$out/code")" = "$1" ] || { cat "$out/errors" >> "$out/said"; fail "$CUR: exit $(cat "$out/code")" "$out/said"; }; }
rules() { grep -v '^catalogs: ' "$out/said" | cut -f1,2 | tr '\t' ' ' | paste -sd'|' -; }
for place in "$base/base" "$orders/orders"; do
  catalogs lock "${place%/*}"
  ends 0
  [ "$(wc -l < "$product/$place.lock")" = 1 ] || fail "$CUR: it wrote $place.lock"
  cp "$out/said" "$product/$place.lock"
done
[ "$(head -n 1 "$product/$orders/orders.lock")" = "lock 1 shop.orders 1" ] || fail "$CUR: the first line" "$product/$orders/orders.lock"
grep -qxF 'range field total -100 100' "$product/$orders/orders.lock" || fail "$CUR: no range" "$product/$orders/orders.lock"
in_git add -A
in_git commit -q -m locks

begin "tools/catalogs.sh check: two catalogs that match their locks and the base are no finding"
catalogs check HEAD
ends 0
grep -qxF 'catalogs: 2 catalogs with 2 entries, 2 locks of the base, 0 findings' "$out/said" || fail "$CUR" "$out/said"

begin "a range that source and lock narrow together is refused, and so is another type; a wider range is not"
sed -i 's/-100, 100/-100, 99/' "$product/$orders/orders.c"
catalogs lock "$orders"
cp "$out/said" "$product/$orders/orders.lock"
catalogs check HEAD
ends 1
[ "$(rules)" = "range-tightened shop.orders" ] || fail "$CUR: $(rules)" "$out/said"
sed -i 's/-100, 99/-100, 101/' "$product/$orders/orders.c"
catalogs lock "$orders"
cp "$out/said" "$product/$orders/orders.lock"
catalogs check HEAD
ends 0
sed -i 's/"code", EV_U32/"code", EV_I32/; s/uint32_t code/int32_t code/' "$product/$base/base.c"
catalogs lock "$base"
cp "$out/said" "$product/$base/base.lock"
catalogs check HEAD
ends 1
[ "$(rules)" = "entry-changed base|lock-not-extending-base base" ] || fail "$CUR: $(rules)" "$out/said"
in_git checkout -f

begin "a finding in the source is named, and no lock is printed for it"
sed -i 's/"order", EV_U64/"order", EV_I64/' "$product/$orders/orders.c"
catalogs check HEAD
ends 1
[ "$(rules)" = "entry-layout-rule shop.orders" ] || fail "$CUR: $(rules)" "$out/said"
catalogs lock "$orders"
ends 1
[ ! -s "$out/said" ] && grep -q '^row-type' "$out/errors" || fail "$CUR: a lock" "$out/said"
in_git checkout -f

begin "a catalog without a lock is named, but not in a directory left out, whose locks on the base do not count either"
sed 's/base_/play_/g; s/"base"/"play"/' "$product/$base/base.c" > "$product/tools/play/play.c"
catalogs check HEAD
ends 1
[ "$(cut -f1,3 "$out/said" | head -n 1)" = "$(printf 'catalog-unlisted\t{"object":"play_catalog","path":"tools/play/play.c"}')" ] || fail "$CUR: $(rules)" "$out/said"
cp "$product/$base/base.lock" "$product/tools/play/play.lock"
in_git add -A
in_git commit -q -m play
catalogs check HEAD --without tools
ends 0
grep -qF ' 2 locks of the base, ' "$out/said" || fail "$CUR: the base" "$out/said"
in_git reset -q --hard HEAD~1

begin "a name that does not follow the directory is named; a lock that is a link, two locks and an unknown base stop it"
sed -i 's/"systems\/shop" = "shop"/"systems\/shop" = "store"/' "$product/names.toml"
catalogs check HEAD
ends 1
[ "$(rules)" = "catalog-name-path shop.orders" ] || fail "$CUR: $(rules)" "$out/said"
in_git checkout -f
cp "$product/$base/base.lock" "$product/$base/twin.lock"
catalogs check HEAD
ends 2
mv "$product/$base/twin.lock" "$product/$base/base.txt"
ln -sf base.txt "$product/$base/base.lock"
catalogs check HEAD
ends 2
grep -q 'is a link' "$out/errors" || fail "$CUR: no word of the link" "$out/errors"
in_git checkout -f
catalogs check no-such-commit
ends 2

echo "ALL CHECKS PASSED ($step)"
