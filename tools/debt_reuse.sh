#!/usr/bin/env bash
# tools/debt_reuse.sh, for tools/debt.sh --work and --reuse: a scan reads its source, the files that source includes, and the gate's, clang's and
# the sysroot's headers. A run that keeps its work directory records all of them, and a later run over another state of the product takes the
# results whose files are byte for byte the same.
#   debt_reuse.sh key              writes $work/scan_key: the sum of the scanner, how it is called, clang, the flags, the cell and every header outside the product,
#                                  and $work/names: every file of the product, the generated ones too, and $work/scan_tree: where the tree is
#   debt_reuse.sh record           after the scans: $work/inputs.tsv (RESULT<TAB>FILE, every file of the product that a scan read) and
#                                  $work/sums.tsv (FILE<TAB>SHA256)
#   debt_reuse.sh take DIR         before the scans: links the results of DIR, the work directory of an earlier run, that are valid here into $out/units, and
#                                  lists them in $work/taken
# Not taken: every result when the keys differ, or when a file that is new or gone has the name of a header outside the product (it could be found in
# its place); a result with a file that differs, is gone, or has the name of a file that is new or gone (an #include could now find another);
# a result with a file that asks what can be included (__has_include, __has_embed); a result that failed, or that holds the path of its tree.
# Reads work, tree, out, cell, programs, resources and sysroot.
# shellcheck disable=SC2154 # work, tree, out, cell, programs, resources and sysroot come from tools/debt.sh
set -euo pipefail
export LC_ALL=C
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
cd "$tree"

outside() { # the directories with headers that are not the product's
  local directory
  for directory in "$resources/include" "$sysroot/usr/include" gate/rt gate/ctest gate/third_party buck-out/v2/art/root/third_party/mbedtls/include; do
    [ ! -d "$directory" ] || echo "$directory"
  done
}

key() {
  local clang
  mapfile -d '' -t compiler < "$work/compiler"
  clang=${compiler[0]}
  {
    sha256sum < "$programs/rigor-scan"
    sha256sum < "$here/debt_scan.sh"
    "$here/debt_scan.sh" ${policy:+--policy "$policy"} house-mode
    sha256sum < "$clang"
    printf '%s\n' "$cell" "${compiler[@]:1}" | awk -v tree="$tree" -v resources="$resources" -v sysroot="$sysroot" '
      function without(path, name,    at) { while ((at = index($0, path)) > 0) $0 = substr($0, 1, at - 1) name substr($0, at + length(path)) }
      { without(tree, "TREE"); without(resources, "RESOURCES"); without(sysroot, "SYSROOT"); print }'
    while IFS= read -r directory; do (cd "$directory" && find -L . -type f -print0 | sort -z | xargs -0 -r sha256sum); done < <(outside)
  } | sha256sum > "$work/scan_key"
  echo "$tree/" > "$work/scan_tree"
  find -L . -path ./gate -prune -o -path ./buck-out/v2/art -prune -o -path ./buck-out/v2/gen/gate/rt -prune -o -path ./buck-out/v2/gen/gate/ctest -prune -o \
    -path "./$out/units" -prune -o -path "./$out/modules" -prune -o -type f -print |
    sed 's,^\./,,' | sort > "$work/names"
}

record() {
  (cd "$out/units" && find . -name '*.json' -type f -print0 |
    xargs -0 -r grep -HoE '"bytes":[0-9]+,"lines":[0-9]+,"longest_line":[0-9]+,"path":"[^"]*"') |
    sed -E 's,^\./(.*\.json):"bytes":.*"path":"([^"]*)"$,\1\t\2,' > "$work/inputs.tsv"
  awk -F'\t' '{ result = $1; gsub(/[\/:]/, "_", result); print result "/" $2 ".json\t" $2 }' "$work/units.tsv" >> "$work/inputs.tsv"
  # A header of the gate's rt/ and ctest/ is in the key already, so it is left out. A file of the product with the same path is found before it, and
  # stays; when a file of the product deeper down ends in that name, the name says too little, and the scan is made again.
  : > "$work/of_the_gate"
  : > "$work/sums.tsv"
  cut -f2 "$work/inputs.tsv" | sort -u | while IFS= read -r name; do
    case $name in
      rt/* | ctest/*)
        if [ -f "$name" ] || [ ! -f "gate/$name" ]; then printf '%s\0' "$name"
        else
          deeper=$(end="/$name" awk 'BEGIN { end = ENVIRON["end"] } substr($0, length($0) - length(end) + 1) == end { found = 1; exit } END { print found + 0 }' "$work/names")
          if [ "$deeper" = 1 ]; then printf '%s\tunclear\n' "$name" >> "$work/sums.tsv"; else echo "$name" >> "$work/of_the_gate"; fi
        fi ;;
      *) printf '%s\0' "$name" ;;
    esac
  done | xargs -0 -r sha256sum | sed -E 's/^([0-9a-f]{64})..(.*)$/\2\t\1/' > "$work/sums.new"
  cat "$work/sums.new" >> "$work/sums.tsv"
  awk -F'\t' -v names="$work/of_the_gate" 'BEGIN { while ((getline line < names) > 0) gate[line] = 1 } !($2 in gate)' "$work/inputs.tsv" > "$work/inputs.new"
  mv -f -- "$work/inputs.new" "$work/inputs.tsv"
}

take() {
  local earlier=$1 name
  for name in scan_key scan_tree names inputs.tsv sums.tsv; do
    [ -f "$earlier/$name" ] || { echo "debt_reuse.sh: $earlier has no $name: every source is scanned" >&2; return 0; }
  done
  cmp -s "$earlier/scan_key" "$work/scan_key" || { echo "debt_reuse.sh: another scanner, compiler or header set: every source is scanned" >&2; return 0; }
  comm -3 "$earlier/names" "$work/names" | sed 's,^\t,,; s,.*/,,' | sort -u > "$work/moved"
  while IFS= read -r name; do find -L "$name" -type f; done < <(outside) | sed 's,.*/,,' | sort -u > "$work/outside"
  if [ -n "$(comm -12 "$work/moved" "$work/outside")" ]; then
    echo "debt_reuse.sh: a new or gone file has the name of a header outside the product: every source is scanned" >&2
    return 0
  fi
  cut -f1 "$earlier/sums.tsv" | while IFS= read -r name; do [ ! -f "$name" ] || printf '%s\0' "$name"; done |
    xargs -0 -r sha256sum | sed -E 's/^([0-9a-f]{64})..(.*)$/\2\t\1/' > "$work/sums.here"
  cut -f1 "$work/sums.here" | tr '\n' '\0' | { xargs -0 -r grep -lE '__has_(include|embed)' || true; } > "$work/asks"
  awk -F'\t' -v moved="$work/moved" -v asks="$work/asks" -v here="$work/sums.here" -v sums="$earlier/sums.tsv" -v inputs="$earlier/inputs.tsv" '
    BEGIN {
      while ((getline line < moved) > 0) gone[line] = 1
      while ((getline line < asks) > 0) asking[line] = 1
      while ((getline line < here) > 0) now[line] = 1
      while ((getline line < sums) > 0) {
        split(line, part, "\t"); name = part[1]; sub(/.*\//, "", name)
        same[part[1]] = (line in now) && !(name in gone) && !(part[1] in asking)
      }
      while ((getline line < inputs) > 0) { split(line, part, "\t"); known[part[1]] = 1; if (!same[part[2]]) differs[part[1]] = 1 }
    }
    { result = $1; gsub(/[\/:]/, "_", result); result = result "/" $2 ".json"; if ((result in known) && !(result in differs)) print result }' \
    "$work/units.tsv" > "$work/valid"
  mkdir -p "$out/units"
  local into="$tree/$out/units" way
  (
    cd "$earlier/tree/$out/units"
    while IFS= read -r name; do [ ! -f "$name" ] || printf '%s.rc\0' "$name"; done < "$work/valid" | { xargs -0 -r grep -lx 0 || true; } | sed 's/\.rc$//' > "$work/ended"
    tr '\n' '\0' < "$work/ended" | { xargs -0 -r grep -LF -- "$(cat "$earlier/scan_tree")" || true; } > "$work/linked"
    for way in -l ''; do
      # shellcheck disable=SC2086 # no word when the results are copied, on another file system
      if awk '{ print; print $0 ".rc"; print $0 ".err" }' "$work/linked" | tr '\n' '\0' |
        xargs -0 -r cp -f $way --parents -t "$into" 2> /dev/null; then break; fi
      [ -n "$way" ] || exit 1
    done
  )
  mv -f -- "$work/linked" "$work/taken"
  echo "debt_reuse.sh: $(wc -l < "$work/taken") of $(wc -l < "$work/units.tsv") scans are those of $earlier" >&2
}

case ${1:-} in
  key | record) "$1" ;;
  take) take "$(realpath -e -- "$2")" ;;
  *) echo "usage: debt_reuse.sh key|record|take DIR" >&2; exit 2 ;;
esac
