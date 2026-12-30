#!/usr/bin/env bash
# tools/debt_targets.sh TREE OUT PACKAGE...: for tools/debt.sh, in TREE, the targets of the BUCK files below each PACKAGE, one line each:
# LABEL<TAB>KIND<TAB>SOURCES<TAB>DEPS (comma lists, paths from the product root). It writes the header and source of each c_embed into OUT/gen with the
# gate's bin2c, as rules/embed.bzl does, with a line of its own (a c_library of the generated source; a fifth field, `generated`, says that
# this tool wrote the source, as the `scanned` of rules/c.bzl does, and no other line has it), and so for each c_embed of a
# package that the targets depend on, transitively, whose other targets are not measured. The NAME_bytes of a c_shared is made the same way,
# from a stand-in, because nothing is linked here: only its names and its header are read. Each c_library that they depend on and that is not
# measured is a line LABEL<TAB>PACKAGE<TAB>SRCS (the list as it is written) of $work/near.tsv, for tools/debt_near.sh. In a measured package, a macro other than
# c_library, c_binary, c_test, c_fuzz, c_embed and c_shared, a glob with `**` or a source that is not there stops it (exit 2).
# shellcheck disable=SC2154 # work, tree, out, cell, programs, resources and sysroot come from tools/debt.sh
set -euo pipefail
export LC_ALL=C
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
tree=$1 out=$2
shift 2
cd "$tree"
stop() { echo "debt_targets.sh: $1" >&2; exit 2; }
# The functions answer in a variable: a large product has thousands of targets, and a subshell for each field of each is most of the time.
field() { # field LINE KEY: the value of KEY in $value, empty without one
  value=$'\t'$1$'\t'
  case $value in
    *$'\t'"$2="*) value=${value#*$'\t'"$2="} value=${value%%$'\t'*} ;;
    *) value= ;;
  esac
}
files_of() { # files_of PACKAGE LIST: the files of a comma list in ${found[@]}, each glob expanded in the package, as paths from the root
  local package=$1 item
  local -a items matches
  found=()
  IFS=, read -ra items <<< "$2"
  for item in "${items[@]}"; do
    case $item in
      glob:*'**'*) stop "$package: a glob with ** is not read: ${item#glob:}" ;;
      glob:*) mapfile -t matches < <(compgen -G "$package/${item#glob:}" | sort || true); found+=("${matches[@]}") ;;
      *) [ -f "$package/$item" ] || stop "$package: no file $item"; found+=("$package/$item") ;;
    esac
  done
}
label_of() { # label_of PACKAGE DEP: the dep as a full label in $value
  case $2 in
    :*) value="//$1$2" ;;
    //*:*) value=$2 ;;
    //*) value="$2:${2##*/}" ;;
    *) value=$2 ;;
  esac
}
embed() { # embed PACKAGE LINE: the header and source of one c_embed
  local package=$1 line=$2 name symbol size nul source
  field "$line" name; name=$value
  field "$line" symbol; symbol=$value
  field "$line" max_bytes; size=$value
  field "$line" nul; nul=$value
  field "$line" src; source=$value
  mkdir -p "$out/gen/$package"
  local -a words=(--symbol "$symbol" --max-bytes "${size:-1048576}" --header "$package/$name.h" --src "$package/$source"
    --out-h "$out/gen/$package/$name.h" --out-c "$out/gen/$package/$name.c")
  if [ "$nul" = True ]; then words+=(--nul); fi
  "$programs/bin2c" "${words[@]}" > /dev/null || stop "$package: bin2c refused $name"
  printf '//%s:%s\tc_library\t%s\t\tgenerated\n' "$package" "$name" "$out/gen/$package/$name.c"
}
shared() { # shared PACKAGE LINE: the header and source of the bytes of one c_shared, whose content is a stand-in
  local package=$1 name
  field "$2" bytes; [ "$value" != False ] || return 0
  field "$2" name; name=$value
  mkdir -p "$out/gen/$package"
  printf 'stand-in' > "$out/gen/$package/$name.so"
  "$programs/bin2c" --symbol "${name}_bytes" --max-bytes 16 --header "$package/${name}_bytes.h" --src "$out/gen/$package/$name.so" \
    --out-h "$out/gen/$package/${name}_bytes.h" --out-c "$out/gen/$package/${name}_bytes.c" > /dev/null || stop "$package: bin2c refused ${name}_bytes"
  printf '//%s:%s_bytes\tc_library\t%s\t\tgenerated\n' "$package" "$name" "$out/gen/$package/${name}_bytes.c"
}
pending=()
declare -A read_packages=()
deps_of() { # deps_of PACKAGE LINE: the deps and exported deps of a target in ${deps[@]}, as full labels, each once
  local dep
  local -a named
  local -A seen=()
  field "$2" deps; dep=$value
  field "$2" exported_deps
  IFS=, read -ra named <<< "$dep,$value"
  deps=()
  for dep in "${named[@]}"; do
    [ -n "$dep" ] || continue
    label_of "$1" "$dep"
    if [ -z "${seen[$value]:-}" ]; then seen[$value]=1; deps+=("$value"); fi
  done
}
joined() { local IFS=,; value="$*"; }
target() { # target PACKAGE LINE: the line of one measured target; its deps wait in `pending` for their c_embed headers
  local package=$1 line=$2 kind name sources file
  local -a compiled=()
  kind=${line%%$'\t'*}
  field "$line" name; name=$value
  case $kind in
    c_embed) embed "$package" "$line"; return ;;
    c_shared) shared "$package" "$line"; return ;;
    c_library | c_binary | c_test | c_fuzz) ;;
    *) stop "$package: the macro $kind is not read" ;;
  esac
  field "$line" srcs
  files_of "$package" "$value"
  for file in "${found[@]}"; do case $file in *.c) compiled+=("$file") ;; esac; done
  joined "${compiled[@]}"; sources=$value
  deps_of "$package" "$line"
  pending+=("${deps[@]}")
  joined "${deps[@]}"
  printf '//%s:%s\t%s\t%s\t%s\n' "$package" "$name" "$kind" "$sources" "$value"
}
needed() { # needed PACKAGE LINE: a target of a package that is not measured: its c_embed header, and its deps wait in `pending`
  case ${2%%$'\t'*} in
    c_embed) embed "$1" "$2" ;;
    c_shared) shared "$1" "$2" ;;
    c_library | c_binary | c_test | c_fuzz) near "$1" "$2"; deps_of "$1" "$2"; pending+=("${deps[@]}") ;;
  esac
}
near() { # near PACKAGE LINE: the line of one c_library outside the run
  local name
  [ "${2%%$'\t'*}" = c_library ] || return 0
  field "$2" name; name=$value
  field "$2" srcs
  printf '//%s:%s\t%s\t%s\n' "$1" "$name" "$1" "$value" >> "$work/near.tsv"
}
read_package() { # read_package DIRECTORY FUNCTION: FUNCTION for each target of DIRECTORY/BUCK
  local lines line
  read_packages[$1]=1
  lines=$(awk -v package="$1" -f "$here/debt_buck.awk" "$1/BUCK") || exit 2
  while IFS= read -r line; do [ -z "$line" ] || "$2" "$1" "$line"; done <<< "$lines"
}
: > "$work/near.tsv"
for package in "$@"; do
  [ -d "$package" ] || stop "no package $package"
  while IFS= read -r build; do read_package "${build%/BUCK}" target; done < <(find -L "$package" -name BUCK -type f -not -path '*/buck-out/*' | sort)
done
while [ ${#pending[@]} -gt 0 ]; do
  label=${pending[-1]}
  unset 'pending[-1]'
  directory=${label#//} directory=${directory%%:*}
  if [[ $label = //* ]] && [ -z "${read_packages[$directory]:-}" ] && [ -f "$directory/BUCK" ]; then read_package "$directory" needed; fi
done
