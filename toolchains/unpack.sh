#!/bin/bash
# unpack.sh LIST ARCHIVE OUT MANIFEST KIND STRIP MEMBERS   unpack the MEMBERS into OUT, which must then be exactly the tree of MANIFEST
# unpack.sh LIST ARCHIVE - MANIFEST KIND STRIP MEMBERS     write the MANIFEST of that tree, and nothing else (gen_manifests.sh)
# unpack.sh ... MEMBERS OVERLAY NAMES                     also unpack the names of the file NAMES (exact, one a line) of OVERLAY over the tree: a
#                                                         tar.xz (the run-time libraries of the llvm tree), or a Debian package, whose data.tar.xz
#                                                         is taken out of the ar archive without `ar` (libgcc_eh.a of the sysroot); a name the
#                                                         tree already has is an error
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
deb_data() { # deb_data DEB OUT: the member data.tar.* of the ar archive DEB, into OUT; fails when there is none
  local offset=8 total header name size
  [ "$(head -c 8 "$1")" = '!<arch>' ] || { echo "unpack: $1 is no ar archive" >&2; return 1; }
  total=$(stat -c %s "$1")
  while [ $((offset + 60)) -le "$total" ]; do
    header=$(tail -c +$((offset + 1)) "$1" | head -c 60)
    name=${header:0:16} size=${header:48:10}
    name=${name%% *} size=${size%% *}
    [[ "$size" =~ ^[0-9]+$ ]] || { echo "unpack: a bad member header in $1" >&2; return 1; }
    offset=$((offset + 60))
    case "${name%/}" in
      data.tar.xz|data.tar.gz|data.tar.zst|data.tar.bz2)
        tail -c +$((offset + 1)) "$1" | head -c "$((10#$size))" > "$2"
        return 0
        ;;
    esac
    offset=$((offset + 10#$size + 10#$size % 2))
  done
  echo "unpack: no data.tar.* in $1" >&2
  return 1
}
mkdir -p "$tree"
case $kind in
  zip) unzip -q -W -d "$tree" "$archive" "${members[@]}" < /dev/null >&2 ;;
  tar) tar -xf "$archive" -C "$tree" --no-same-owner --strip-components="$strip" --wildcards --no-wildcards-match-slash "${members[@]}" ;;
  deb)
    data_tar=$(mktemp)
    deb_data "$archive" "$data_tar" || { rm -f -- "$data_tar"; exit 1; }
    tar -xf "$data_tar" -C "$tree" --no-same-owner --strip-components="$strip" --wildcards --no-wildcards-match-slash "${members[@]}"
    rm -f -- "$data_tar"
    ;;
  restored) tar -xf "$archive" -C "$tree" --no-same-owner ;;
  *) echo "unpack: what is $kind?" >&2; exit 2 ;;
esac
if [ "$#" -gt 7 ]; then
  mapfile -t names < "$9"
  [ "${#names[@]}" -gt 0 ] || { echo "unpack: no overlay names" >&2; exit 2; }
  overlay=$8
  if [ "$(head -c 8 "$8")" = '!<arch>' ]; then overlay=$(mktemp) && deb_data "$8" "$overlay" || exit 1; fi
  tar -xf "$overlay" -C "$tree" --no-same-owner --keep-old-files --no-wildcards "${names[@]}"
  [ "$overlay" = "$8" ] || rm -f -- "$overlay"
fi
if [ "$out" = - ]; then bash "$list" "$tree" > "$manifest"; exit; fi
bash "$list" "$tree" "$manifest"
trap - EXIT
