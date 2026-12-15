#!/bin/bash
# unpack.sh LIST ARCHIVE OUT MANIFEST KIND STRIP MEMBERS   unpack the MEMBERS into OUT, which must then be exactly the tree of MANIFEST
# unpack.sh LIST ARCHIVE - MANIFEST KIND STRIP MEMBERS     write the MANIFEST of that tree, and nothing else (gen_manifests.sh)
# unpack.sh ... MEMBERS OVERLAY NAMES                     also unpack the names of the file NAMES (exact, one a line) of the tar.xz OVERLAY over the
#                                                         tree (the run-time libraries of the llvm tree); a name the tree already has is an error
# The names and links in the archive are not trusted, so a tree that was not compared never leaves the action that unpacked it: after a
# failure there is no OUT.
# LIST is tree_manifest.sh. KIND is zip or tar. STRIP is the number of leading directories that the members of a tar lose. KIND restored
# is a tar of a whole tree that GitHub's cache restored (toolchains/prefetched): all of it is unpacked, MEMBERS and STRIP do not apply.
# MEMBERS is a file with one pattern a line. `*` stays inside one directory. A directory with all it holds is `dir/**` in a zip and `dir` in
# a tar. A pattern that matches nothing is an error.
set -euo pipefail
list=$1 archive=$2 out=$3 manifest=$4 kind=$5 strip=$6
mapfile -t members < "$7"
[ "${#members[@]}" -gt 0 ] || { echo "unpack: no members" >&2; exit 2; }
tree=$out
[ "$out" != - ] || tree=$(mktemp -d)
trap 'rm -rf -- "${tree:?}"' EXIT
mkdir -p "$tree"
case $kind in
  zip) unzip -q -W -d "$tree" "$archive" "${members[@]}" < /dev/null >&2 ;;
  tar) tar -xf "$archive" -C "$tree" --no-same-owner --strip-components="$strip" --wildcards --no-wildcards-match-slash "${members[@]}" ;;
  restored) tar -xf "$archive" -C "$tree" --no-same-owner ;;
  *) echo "unpack: what is $kind?" >&2; exit 2 ;;
esac
if [ "$#" -gt 7 ]; then
  mapfile -t names < "$9"
  [ "${#names[@]}" -gt 0 ] || { echo "unpack: no overlay names" >&2; exit 2; }
  tar -xf "$8" -C "$tree" --no-same-owner --keep-old-files --no-wildcards "${names[@]}"
fi
if [ "$out" = - ]; then bash "$list" "$tree" > "$manifest"; exit; fi
bash "$list" "$tree" "$manifest"
trap - EXIT
