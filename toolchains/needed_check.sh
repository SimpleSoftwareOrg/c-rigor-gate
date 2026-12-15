#!/bin/bash
# needed_check.sh OBJDUMP OBJCOPY OUT product FILE [X11=TARGET]...
#                                                    FILE, a linked program, loads nothing but glibc from the machine: each NEEDED is a glibc
#                                                    library, it has no RUNPATH or RPATH, and its program interpreter, if any, is glibc's.
#                                                    X11=TARGET: TARGET, which FILE links, declares system_libs = ["X11"]; FILE may then need
#                                                    the four libraries of X11 too, and OUT names each TARGET
# needed_check.sh OBJDUMP OBJCOPY OUT tree DIR       each ELF file of the toolchain tree DIR loads nothing but glibc from the machine: each NEEDED
#                                                    is a glibc library or found by the file's own RUNPATH (only $ORIGIN, only inside DIR)
# OUT gets each checked file with its NEEDED. Any other NEEDED, a runpath that leads out of the tree, or another interpreter is an error,
# reported for every file at once (docs/toolchain.md, "Known limits"; rules/needed.bzl runs it).
set -euo pipefail
export LC_ALL=C
objdump=$1 objcopy=$2 out=$3 kind=$4 target=$5
shift 5
glibc=" libc.so.6 libm.so.6 libpthread.so.0 libdl.so.2 librt.so.1 libresolv.so.2 libutil.so.1 libmvec.so.1 ld-linux-x86-64.so.2 "
loader=/lib64/ld-linux-x86-64.so.2
x11=" libX11.so.6 libxcb.so.1 libXau.so.6 libXdmcp.so.6 "
bad=0
refuse() { echo "needed_check: $1" >&2; bad=1; }
dynamic() { "$objdump" -p "$1" | awk '$1 == "NEEDED" || $1 == "RUNPATH" || $1 == "RPATH" { print $1, $2 }'; }
is_elf() { [ "$(head -c 4 "$1" | od -A n -t x1 | tr -d ' ')" = 7f454c46 ]; }

interpreter() { # interpreter FILE: the program interpreter FILE names, nothing for none
  local section
  section=$(mktemp)
  "$objcopy" -O binary --only-section=.interp "$1" "$section"
  tr -d '\0' < "$section"
  rm -f -- "$section"
}

undeclared() { # undeclared NAME LIB
  local hint=""
  [[ "$x11" != *" $2 "* ]] || hint=', and no target that it links declares system_libs = ["X11"]'
  refuse "$1 needs $2, which is not part of glibc$hint"
}

product() { # product FILE [X11=TARGET]...
  local file=$1 name=${1##*/} key value names=() used allowed=$glibc declared
  shift
  for declared; do
    [[ "$declared" == X11=?* ]] || { refuse "$declared declares no library that a product may load"; return; }
    allowed=$glibc$x11
  done
  is_elf "$file" || { refuse "$name is no ELF file"; return; }
  while read -r key value; do
    case $key in
      NEEDED) names+=("$value"); [[ "$allowed" == *" $value "* ]] || undeclared "$name" "$value" ;;
      RUNPATH | RPATH) refuse "$name has the $key $value: a product finds no library but glibc's, and those by the loader's own paths" ;;
    esac
  done < <(dynamic "$file")
  used=$(interpreter "$file")
  [ -z "$used" ] || [ "$used" = "$loader" ] || refuse "$name has the program interpreter $used, not $loader"
  printf '%s:%s\n' "$name" "$(printf ' %s' "${names[@]}")" > "$out"
  for declared; do printf 'X11 of the machine, declared by %s\n' "${declared#X11=}" >> "$out"; done
}

found() { # found FILE LIB RUNPATH TREE: LIB is a file of TREE that a $ORIGIN entry of RUNPATH names
  local entry dir place
  local IFS=:
  for entry in $3; do
    [[ "$entry" == '$ORIGIN'* ]] || continue
    dir=$(dirname "$1")${entry#'$ORIGIN'}
    [ -f "$dir/$2" ] || continue
    place=$(realpath "$dir/$2")
    [[ "$place" == "$4"/* ]] && return 0
  done
  return 1
}

inside() { # inside NAME KEY RUNPATH: every entry of RUNPATH starts with $ORIGIN
  local entry
  local IFS=:
  for entry in $3; do [[ "$entry" == '$ORIGIN'* ]] || refuse "$1 has the $2 entry $entry, which is not inside the tree"; done
}

member() { # member FILE TREE: one line of OUT
  local key value names=() runpath=""
  while read -r key value; do
    case $key in
      NEEDED) names+=("$value") ;;
      RUNPATH | RPATH) runpath=$value; inside "${1#"$2"/}" "$key" "$value" ;;
    esac
  done < <(dynamic "$1")
  for value in "${names[@]}"; do
    [[ "$glibc" == *" $value "* ]] || found "$1" "$value" "$runpath" "$2" || refuse "${1#"$2"/} needs $value, which is neither glibc nor in the tree"
  done
  printf '%s:%s\n' "${1#"$2"/}" "$(printf ' %s' "${names[@]}")"
}

tree() { # tree DIR
  local root file count=0
  root=$(realpath "$1")
  while IFS= read -r -d '' file; do
    is_elf "$file" || continue
    member "$file" "$root"
    count=$((count + 1))
  done < <(find "$root" -type f -print0 | sort -z) > "$out"
  [ "$count" -gt 0 ] || refuse "no ELF file in $1"
}

case $kind in
  product) product "$target" "$@" ;;
  tree) tree "$target" ;;
  *) echo "needed_check: what is $kind?" >&2; exit 2 ;;
esac
exit "$bad"
