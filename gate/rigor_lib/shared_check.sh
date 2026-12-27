#!/bin/bash
# shared_check.sh OBJDUMP NM STRIP release|san SYMBOL MAX_BYTES LINKED OUT DIGEST LIBC INPUT...
# LINKED, a shared object with its symbol table, becomes OUT (stripped) with its SHA-256 in DIGEST when it
#   - needs no library and names no RUNPATH, RPATH or program interpreter
#   - shows exactly SYMBOL
#   - asks for nothing but memcpy, memset, memmove and memcmp
#   - brings no function of its own under a name of the C library (the list LIBC), but for strlen, bcmp, memchr and explicit_bzero: no INPUT
#     defines one. Such a getrandom, clock or allocator would pass the list above, and nobody would see what it returns
#   - runs nothing when it is loaded or unloaded: no _init, _fini, constructor or ifunc
#   - has no memory that can be written after loading: each writable segment lies inside RELRO; none can be written and run, the stack
#     cannot be run, and there is no thread data. Segments and flags decide, never the name of a section
#   - has at most MAX_BYTES bytes when stripped
# san: the sanitizer's symbols, its constructors and its writable tables are allowed and the size is not judged. For tests only.
# Every fault is reported at once. A tool that fails ends the check with its error, never with a file (docs/toolchain.md, "One part as a
# shared object"; rules/shared.bzl runs it).
set -euo pipefail
export LC_ALL=C
objdump=$1 nm=$2 strip=$3 kind=$4 symbol=$5 most=$6 linked=$7 out=$8 digest=$9 libc=${10}
shift 10
bad=0
refuse() { echo "shared_check: $1" >&2; bad=1; }
[ "$kind" = release ] || [ "$kind" = san ] || { echo "shared_check: what is $kind?" >&2; exit 2; }

private=$("$objdump" -p "$linked")
shown=$("$nm" -D --defined-only --format=just-symbols "$linked" | sort -u)
asked=$("$nm" -D --undefined-only --format=just-symbols "$linked" | sort -u)
symbols=$("$nm" "$linked")
brought=$("$nm" --defined-only --extern-only --format=just-symbols "$@")
[ -s "$libc" ] || { echo "shared_check: no names of the C library" >&2; exit 2; }
table=$("$objdump" -t "$linked")
relocations=$("$objdump" -R "$linked")
segments=$(awk '$2 == "off" { type = $1; start = $5 } $1 == "filesz" { print type, start, $4, $6 }' <<< "$private")

while read -r key value _; do
  case $kind:$key in
    *:NEEDED) refuse "it needs the library $value; it may need none" ;;
    *:RUNPATH | *:RPATH) refuse "it has the $key $value" ;;
    *:INTERP) refuse "it names a program interpreter" ;;
    *:TEXTREL) refuse "its code is changed when it is loaded (TEXTREL)" ;;
    *:INIT | *:FINI | *:PREINIT_ARRAY | release:INIT_ARRAY | release:FINI_ARRAY) refuse "it runs code when it is loaded or unloaded ($key)" ;;
  esac
done <<< "$private"

[ "$shown" = "$symbol" ] || refuse "it shows $(tr '\n' ' ' <<< "${shown:-nothing}"), not exactly $symbol"

for name in $asked; do
  case $kind:${name%%@*} in
    *:memcpy | *:memset | *:memmove | *:memcmp) ;;
    san:__asan_* | san:__ubsan_* | san:__sanitizer_* | san:__lsan_*) ;;
    *) refuse "it asks for ${name%%@*}; it may ask for memcpy, memset, memmove and memcmp only" ;;
  esac
done

own=$(awk 'NR == FNR { libc[$1]; next } $1 in libc && $1 !~ /^(strlen|bcmp|memchr|explicit_bzero)$/ { print $1 }' "$libc" - <<< "$brought" | sort -u | tr '\n' ' ')
[ -z "$own" ] || refuse "it brings its own ${own% }; of the C library's names it may bring strlen, bcmp, memchr and explicit_bzero only"

chosen=$(awk 'NF > 1 && $(NF - 1) == "i" { print $NF }' <<< "$symbols" | sort -u | tr '\n' ' ')
[ -z "$chosen" ] && [[ "$relocations" != *IRELATIVE* ]] || refuse "it chooses a function when it is loaded (ifunc): ${chosen:-IRELATIVE}"

[[ "$segments" == *LOAD* ]] || refuse "it has no segment to load"
closed_from=0 closed_to=0
while read -r type start size flags; do
  [ "$type" != RELRO ] || closed_from=$((start)) closed_to=$((start + size))
done <<< "$segments"
open="" # the parts "from to" that stay writable
while read -r type start size flags; do
  [[ "$flags" != *w*x* ]] || refuse "its $type can be written and run ($flags)"
  [ "$kind" = release ] || continue
  [ "$type" != TLS ] || refuse "it has thread data"
  [ "$type" = LOAD ] && [[ "$flags" == *w* ]] || continue
  [ $((start)) -ge "$closed_from" ] && [ $((start + size)) -le "$closed_to" ] || open+="$((start)) $((start + size))"$'\n'
done <<< "$segments"
if [ -n "$open" ]; then
  names=$(awk 'substr($0, 18, 7) ~ /O/ { print $1, $NF }' <<< "$table" | sort -u | while read -r place name; do
    at=$((16#$place))
    [ "$at" -lt "$closed_from" ] || [ "$at" -ge "$closed_to" ] || continue
    while read -r from to; do [ -z "$from" ] || [ "$at" -lt "$from" ] || [ "$at" -ge "$to" ] || printf '%s ' "$name"; done <<< "$open"
  done)
  refuse "it has data that stays writable: ${names:-unnamed}"
fi
[ "$bad" = 0 ] || exit 1

"$strip" --strip-all -o "$out" "$linked"
size=$(wc -c < "$out")
[ "$kind" = san ] || [ "$size" -le "$most" ] || { refuse "it has $size bytes, max_bytes is $most"; exit 1; }
sum=$(sha256sum < "$out")
printf '%s\n' "${sum%% *}" > "$digest"
