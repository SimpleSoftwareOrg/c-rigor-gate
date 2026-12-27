#!/bin/bash
# shared_check.sh OBJDUMP NM STRIP release|san SYMBOL MAX_BYTES LINKED OUT DIGEST
# LINKED, a shared object with its symbol table, becomes OUT (stripped) with its SHA-256 in DIGEST when it
#   - needs no library and names no RUNPATH, RPATH or program interpreter
#   - shows exactly SYMBOL
#   - asks for nothing but memcpy, memset, memmove and memcmp
#   - has only sections of the list below: no writable data, no thread data, nothing that runs when it is loaded
#   - has at most MAX_BYTES bytes when stripped
# san: the same, but the sanitizer's symbols and its data are allowed and the size is not judged. Such a file is for tests only.
# Every fault is reported at once (docs/toolchain.md, "One part as a shared object"; rules/shared.bzl runs it).
set -euo pipefail
export LC_ALL=C
objdump=$1 nm=$2 strip=$3 kind=$4 symbol=$5 most=$6 linked=$7 out=$8 digest=$9
bad=0
refuse() { echo "shared_check: $1" >&2; bad=1; }
[ "$kind" = release ] || [ "$kind" = san ] || { echo "shared_check: what is $kind?" >&2; exit 2; }

private=$("$objdump" -p "$linked")
while read -r key value _; do
  case $key in
    NEEDED) refuse "it needs the library $value; it may need none" ;;
    RUNPATH | RPATH) refuse "it has the $key $value" ;;
    INTERP) refuse "it names a program interpreter" ;;
  esac
done <<< "$private"

shown=$("$nm" -D --defined-only --format=just-symbols "$linked" | sort -u)
[ "$shown" = "$symbol" ] || refuse "it shows $(tr '\n' ' ' <<< "${shown:-nothing}"), not exactly $symbol"

asked=$("$nm" -D --undefined-only --format=just-symbols "$linked" | sort -u)
for name in $asked; do
  case $kind:${name%%@*} in
    *:memcpy | *:memset | *:memmove | *:memcmp) ;;
    san:__asan_* | san:__ubsan_* | san:__sanitizer_* | san:__lsan_*) ;;
    *) refuse "it asks for ${name%%@*}; it may ask for memcpy, memset, memmove and memcmp only" ;;
  esac
done

if [ "$kind" = release ]; then
  allowed=" .dynsym .gnu.version .gnu.version_d .gnu.version_r .gnu.hash .dynstr .rela.dyn .rela.plt .rodata .eh_frame_hdr .eh_frame .text .plt .data.rel.ro .dynamic .got .got.plt .relro_padding .comment .symtab .shstrtab .strtab "
  table=$("$objdump" -t "$linked")
  while read -r number section size _; do
    [[ "$number" =~ ^[0-9]+$ && "$section" == .* ]] || continue
    [[ "$allowed" != *" $section "* ]] && [[ ! "$size" =~ ^0+$ ]] || continue
    names=$(awk -v section="$section" '{ for (at = 1; at < NF; at++) if ($at == section) { if ($NF != section) print $NF; break } }' <<< "$table" | sort -u | tr '\n' ' ')
    refuse "it has the section $section${names:+ with $names}: a shared object has no writable data and runs nothing when it is loaded"
  done < <("$objdump" -h "$linked")
  chosen=$("$nm" "$linked" | awk '$(NF - 1) == "i" { print $NF }' | sort -u | tr '\n' ' ')
  relocations=$("$objdump" -R "$linked")
  [ -z "$chosen" ] && [[ "$relocations" != *IRELATIVE* ]] || refuse "it chooses a function when it is loaded (ifunc): ${chosen:-IRELATIVE}"
  [[ "$private" == *RELRO* ]] || refuse "its tables with addresses stay writable (no RELRO)"
fi
[ "$bad" = 0 ] || exit 1

"$strip" --strip-all -o "$out" "$linked"
size=$(wc -c < "$out")
[ "$kind" = san ] || [ "$size" -le "$most" ] || { refuse "it has $size bytes, max_bytes is $most"; exit 1; }
sum=$(sha256sum < "$out")
printf '%s\n' "${sum%% *}" > "$digest"
