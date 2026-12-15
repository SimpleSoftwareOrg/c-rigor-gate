#!/bin/bash
# deb_data.sh DEB OUT: the member data.tar.xz of the Debian package DEB (an ar archive), into OUT, without `ar`, which the workers lack.
# No pipefail: `head -c` ends its pipe early, as it should, and `tail` then dies of SIGPIPE.
set -eu
deb_data() { # deb_data DEB OUT: the member data.tar.xz of the ar archive DEB, into OUT; fails when there is none
  local offset=8 total header name size
  [ "$(head -c 8 "$1")" = '!<arch>' ] || { echo "unpack: $1 is no ar archive" >&2; return 1; }
  total=$(stat -c %s "$1")
  while [ $((offset + 60)) -le "$total" ]; do
    header=$(tail -c +$((offset + 1)) "$1" | head -c 60)
    name=${header:0:16} size=${header:48:10}
    name=${name%% *} size=${size%% *}
    [[ "$size" =~ ^[0-9]+$ ]] || { echo "unpack: a bad member header in $1" >&2; return 1; }
    offset=$((offset + 60))
    if [ "${name%/}" = data.tar.xz ]; then tail -c +$((offset + 1)) "$1" | head -c "$((10#$size))" > "$2"; return 0; fi
    offset=$((offset + 10#$size + 10#$size % 2))
  done
  echo "unpack: no data.tar.xz in $1" >&2
  return 1
}
deb_data "$1" "$2"
