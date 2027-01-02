#!/bin/sh
# runtime_names.sh NM OUT WORK GLIBC LINK_COUNT OWN_OBJECT LINK [OWN_OBJECT LINK ...] ARCHIVE...: every name that the runtimes of a program define,
# sorted, into OUT (rules/runtime_names.bzl). GLIBC is the list of the shared libraries of glibc. Each LINK is what the linker wrote with
# `--dependency-file`: the files that one link read, OWN_OBJECT (the empty program) among them. Each ARCHIVE is a library of the gate that a test links.
# A file that is no object, no archive and no library must be a linker script or a list of symbols, or the list fails: nothing is skipped silently.
set -eu
nm="$1" out="$2" work="$3" glibc="$4" count="$5"
shift 5
fail() { echo "runtime_names: $1" >&2; exit 1; }
names_of() { # names_of FILE: the names that it defines for others
  case "$(head -c 7 "$1" | LC_ALL=C tr -cd 'A-Za-z!<>')" in
    '!<arch>') "$nm" --quiet -g --defined-only --just-symbol-name "$1" ;;
    ELF*)
      case "$1" in
        *.o) "$nm" --quiet -g --defined-only --just-symbol-name "$1" ;;
        *) "$nm" --quiet -D --defined-only --just-symbol-name "$1" ;;
      esac ;;
    *)
      case "$1" in
        *.so | *.a.syms) ;;
        *) fail "$1 is no object, no archive and no library" ;;
      esac ;;
  esac
}
add() { # add FILE
  names_of "$1" > "$work/names" || fail "no names of $1"
  cat "$work/names" >> "$work/found"
}
mkdir -p "$work"
[ -s "$glibc" ] || fail "the list of glibc is empty"
cat "$glibc" > "$work/found"
while [ "$count" -gt 0 ]; do
  own="$1"
  sed -e '1d' -e '/^$/,$d' -e 's/^ //' -e 's/ \\$//' "$2" > "$work/read"
  grep -q -x -F "$own" "$work/read" || fail "$2 does not name $own"
  grep -q '/libc\.so\.6$' "$work/read" || fail "$2 names no glibc"
  while read -r file; do
    [ "$file" = "$own" ] || add "$file"
  done < "$work/read"
  shift 2
  count=$((count - 1))
done
for archive in "$@"; do
  add "$archive"
  [ -s "$work/names" ] || fail "$archive defines nothing"
done
# `main` is the one name that a program must define: the archive of the fuzzer has one of its own, which `symbols` keeps for it.
sed -e 's/@.*//' -e '/:$/d' -e '/^$/d' -e '/^main$/d' "$work/found" | LC_ALL=C sort -u > "$out"
