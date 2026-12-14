# selftest/part.sh: sourced by a selftest in parts, after its line parts=COUNT, with the selftest's arguments. It sets part to all (no
# argument: the whole selftest) or to K for --part K, K from 1 to COUNT; any other argument is exit 2. A whole run runs every part, so the
# parts together are the whole selftest. tools/validate.sh runs one part with VALIDATE_PART, and selftest/hosted_test reads parts=COUNT.
# in_part K...: this run runs one of the parts K (a whole run runs them all).
part=all
case "$#:${1:-}" in
  0:) ;;
  2:--part) part=$2 ;;
  *) part=unknown ;;
esac
[[ $part = all || ($part =~ ^[1-9][0-9]*$ && $part -le $parts) ]] || { echo "usage: $0 [--part K], K from 1 to $parts" >&2; exit 2; }
in_part() {
  local one
  [ "$part" = all ] && return 0
  for one; do [ "$one" = "$part" ] && return 0; done
  return 1
}
