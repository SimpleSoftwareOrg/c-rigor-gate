# Shared polling helper for shell tests: wait until a condition command holds, or give up after a bounded number of tries.
# shellcheck shell=sh
# Source this file (POSIX sh or bash): . "$root/tools/testtime/until.sh"
# Usage: until_holds [--tries N] [--pause S] [--] COMMAND [ARG...]
# Returns 0 when COMMAND succeeds (held), 1 when tries run out (hung), 2 on bad usage.
# Never reads a clock and never reports a duration.
# This file is the only shell test helper allowed to call sleep.

until_holds() {
  _until_tries=3000
  _until_pause=0.02
  while [ "$#" -gt 0 ]; do
    case "$1" in
      --tries)
        [ "$#" -ge 2 ] || return 2
        _until_tries="$2"
        shift 2
        ;;
      --pause)
        [ "$#" -ge 2 ] || return 2
        _until_pause="$2"
        shift 2
        ;;
      --)
        shift
        break
        ;;
      -*)
        return 2
        ;;
      *)
        break
        ;;
    esac
  done
  case "$_until_tries" in
    ''|0*|*[!0-9]*) return 2 ;;
  esac
  case "$_until_pause" in
    ''|.|*[!0-9.]*|*.*.*) return 2 ;;
  esac
  [ "$#" -gt 0 ] || return 2
  _until_step=0
  while [ "$_until_step" -lt "$_until_tries" ]; do
    if "$@"; then
      return 0
    fi
    _until_step=$((_until_step + 1))
    if [ "$_until_step" -lt "$_until_tries" ]; then
      sleep "$_until_pause"
    fi
  done
  return 1
}
