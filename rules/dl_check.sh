#!/bin/bash
# dl_check.sh NM OUT [TARGET FILE]... : FILE, an archive or object of TARGET, is linked into a program, and TARGET does not declare
# system_libs = ["dl"]. It may not ask for a function that opens other files, under no version of its name and not weakly
# (docs/toolchain.md, "What may open a library"; rules/needed.bzl runs it). OUT names the files that were read and who asks for a known name.
set -euo pipefail
shopt -s inherit_errexit # a tool that dies inside $(...) ends the check
export LC_ALL=C
nm=$1 out=$2 bad=0
shift 2
# Every function of glibc that opens a library, one row for each way. Each name has a case in selftest/shared.sh.
loader='dlopen|dlmopen|dlsym|dlvsym|_dl_.*|__libc_dl.*'
# A character set is a file: the first one of the machine that GCONV_PATH, LOCPATH or the locale names.
sets='iconv_open|__gconv.*|(d|dc|n|dn|dcn)?gettext|bind_textdomain_codeset|setlocale|newlocale'
# libnss_NAME.so.2: the machine's file nsswitch.conf names it, and __nss_configure_lookup lets the program name it.
databases='__?nss_.*|(get|set|end)(pw|gr|sp|sg|host|net|netgr|proto|serv|rpc|alias)ent(_r)?|getpw|getpw(nam|uid)(_r)?|getgr(nam|gid)(_r)?'
databases+='|getspnam(_r)?|getsgnam(_r)?|getgrouplist|initgroups|innetgr|gethostby(name|name2|addr)(_r)?|getnetby(name|addr)(_r)?'
databases+='|getprotoby(name|number)(_r)?|getservby(name|port)(_r)?|getrpcby(name|number)(_r)?|getaliasbyname(_r)?|ether_(hostton|ntohost)|getnameinfo'
databases+='|getaddrinfo_a|gethostid|getlogin(_r)?|cuserid|grantpt|openpty|forkpty|glob(64)?|wordexp|ruserok(_af)?|iruserok(_af)?|rcmd(_af)?|rexec(_af)?'
databases+='|internal_(get|set|end)netgrent(_r)?|ivaliduser'
# Sun RPC, which a program can still name by its version: hosts, users and public keys
databases+='|callrpc|clnt_create|getrpcport|get(public|secret)key|getnetname|(host|user)2netname|netname2(host|user)|authdes_(pk_create|create|getucred)'
unwinder='backtrace|pthread_exit|pthread_cancel|pthread_unwind(_next)?|thrd_exit' # libgcc_s.so.1
names="^($loader|(__)?($sets|$databases|$unwinder)(_chk)?)\$" # glibc exports many of them a second time as __NAME, and some as __NAME_chk
known='^getaddrinfo$' # allowed: the document says why
asked() { # asked PATTERN FILE...: which names of the pattern the files ask for. Of several files nm says a header before each ("PATH:", "MEMBER:"): one that
  # reads as a name keeps its colon then
  local symbols pattern=$1
  shift
  symbols=$("$nm" --undefined-only --no-sort --format=just-symbols "$@")
  awk -v names="$pattern" -v files=$# '{ end = files > 1 && /:$/ ? ":" : ""; sub(/@.*/, "") } $0 ~ names { print $0 end }' <<< "$symbols" | sort -u | tr '\n' ' '
}
suspects() { # which files are worth asking alone, one on a line, so that no tool runs for each file. nm says once more what all of them ask for, now
  # with the file in front: "PATH: NAME" or "PATH:MEMBER: NAME", and any part may have a colon of its own. A line counts when a name of the list can be
  # read in it, also one that the first call did not say, for each file that its front can be read as. "all" when this does not tell: no such line, a
  # line with no file of ours in front, a path with a line break, or a header among the names in $all, which is not there when the file is in front
  [[ "${files[*]}" != *$'\n'* && "$all" != *": "* ]] || { echo all; return; }
  { printf '%s\n' "${files[@]}" "" && "$nm" --undefined-only --no-sort --format=just-symbols --print-file-name "${files[@]}"; } | awk -v names="$names|$known" '
    !listed { if ($0 == "") listed = 1; else ours[$0]; next }
    { asks = end = fronts = 0
      for (rest = $0; !asks && (step = index(rest, ": "));) {
        name = rest = substr(rest, step + 2)
        sub(/@.*/, "", name)
        asks = name ~ names
      }
      while ((asks || !fronts) && (step = index(substr($0, end + 1), ":"))) {
        end += step
        front = substr($0, 1, end - 1)
        if (front in ours) { fronts++; if (asks) worth[front] }
      }
      if (!fronts) unclear = 1 }
    END { if (!unclear) for (front in worth) { print front; some = 1 }
      if (!some) print "all" }'
}
targets=() files=() uses=""
while [ $# -gt 0 ]; do targets+=("$1") files+=("$2"); shift 2; done
if [ "${#files[@]}" -gt 0 ]; then
  all=$(asked "$names|$known" "${files[@]}") # one call for all: most programs end here
  if [ -n "$all" ]; then
    who=$(suspects) alone=" " lost=0
    for at in "${!files[@]}"; do
      [ "$who" = all ] || [[ $'\n'"$who"$'\n' == *$'\n'"${files[at]}"$'\n'* ]] || continue
      found=$(asked "$names" "${files[at]}")
      [ -z "$found" ] || { echo "dl_check: ${targets[at]} asks for ${found% }, and does not declare system_libs = [\"dl\"]" >&2; bad=1; }
      allowed=$(asked "$known" "${files[at]}")
      [ -z "$allowed" ] || uses+="known: ${targets[at]} asks for ${allowed% }"$'\n'
      alone+="$found$allowed"
    done
    [ "$bad" = 1 ] || [ -n "$uses" ] || lost=1
    read -ra wanted <<< "$all"
    [ "$who" = all ] || for name in "${wanted[@]}"; do [[ "$alone" == *" $name "* ]] || lost=1; done # each name has a file that asks for it
    [ "$lost" = 0 ] || { echo "dl_check: the files ask for a name that none of them asks for alone" >&2; bad=1; }
  fi
  spelled=$(grep -laF ',ccs=' "${files[@]}") || [ $? = 1 ] # fopen opens a character set for a mode like "r,ccs=NAME"
  for at in "${!files[@]}"; do
    [[ $'\n'"$spelled"$'\n' != *$'\n'"${files[at]}"$'\n'* ]] ||
      { echo "dl_check: ${targets[at]} has the text \",ccs=\", for which fopen opens a library, and does not declare system_libs = [\"dl\"]" >&2; bad=1; }
  done
fi
printf '%s\n' "${targets[@]+"${targets[@]}"}" > "$out"
printf '%s' "$uses" >> "$out"
exit "$bad"
