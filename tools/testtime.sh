#!/usr/bin/env bash
# Check js, py and sh test files for real-clock reads and fixed sleeps (#278).
# Usage: tools/testtime.sh [--list FILE] [--base REV] [ROOT]
# Exit: 0 clean, 1 findings or list policy errors, 2 cannot judge.
set -uo pipefail
export LC_ALL=C

die() { echo "testtime: error: $1" >&2; exit 2; }
usage() { die "usage: tools/testtime.sh [--list FILE] [--base REV] [ROOT]"; }

list_arg='' base_rev='' root='' has_list=0
while [ $# -gt 0 ]; do
  case "$1" in
    --list) [ $# -ge 2 ] || usage; list_arg=$2; has_list=1; shift 2 ;;
    --list=*) list_arg=${1#--list=}; has_list=1; shift ;;
    --base) [ $# -ge 2 ] || usage; base_rev=$2; shift 2 ;;
    --base=*) base_rev=${1#--base=}; shift ;;
    --) shift; [ $# -le 1 ] || usage; [ $# -eq 0 ] || { [ -z "$root" ] || usage; root=$1; }; break ;;
    -*) usage ;;
    *) [ -z "$root" ] || usage; root=$1; shift ;;
  esac
done
root=${root:-.}
[ -d "$root" ] || die "root directory not found: $root"
root_abs=$(cd "$root" && pwd -P) || die "cannot resolve root: $root"
git -C "$root_abs" rev-parse --show-toplevel >/dev/null 2>&1 || die "not a git repository: $root"

default_list="tools/testtime/allowed.tsv"; list_rel=$default_list list_file='' list_label=$default_list
if [ "$has_list" = 1 ]; then
  [ -n "$list_arg" ] && [ -f "$list_arg" ] && [ -r "$list_arg" ] || die "list file not readable: $list_arg"
  list_file=$list_arg list_label=$list_arg
  l_abs=$(cd "$(dirname "$list_arg")" && pwd -P)/$(basename "$list_arg") || die "cannot resolve list: $list_arg"
  case "$l_abs" in "$root_abs"/*) list_rel=${l_abs#"$root_abs"/} ;; esac
elif [ -e "$root_abs/$default_list" ]; then
  [ -f "$root_abs/$default_list" ] && [ -r "$root_abs/$default_list" ] || die "list file not readable: $default_list"
  list_file="$root_abs/$default_list"
fi

work=$(mktemp -d "${TMPDIR:-/tmp}/testtime.XXXXXX") || die "cannot create temp dir"
trap 'rm -rf -- "$work"' EXIT
git -C "$root_abs" ls-files -z --cached --others --exclude-standard >"$work/files.z" || die "git ls-files failed"
[ "$(tr -cd '\t\n\r' <"$work/files.z" | wc -c)" = 0 ] || die "file name contains tab or line end"
tr '\0' '\n' <"$work/files.z" >"$work/files"

base_file='' base_missing=0
if [ -n "$base_rev" ]; then
  git -C "$root_abs" rev-parse --verify --quiet "$base_rev^{commit}" >/dev/null 2>&1 || die "unknown revision: $base_rev"
  if git -C "$root_abs" cat-file -e "$base_rev:$list_rel" 2>/dev/null; then
    base_file="$work/base.tsv"; git -C "$root_abs" show "$base_rev:$list_rel" >"$base_file" || die "cannot read $base_rev:$list_rel"
  else base_missing=1; fi
fi

awk -v root="$root_abs" -v flist="$work/files" -v lfile="$list_file" -v llabel="$list_label" \
    -v bfile="$base_file" -v brev="$base_rev" -v lrel="$list_rel" \
    -v errf="$work/err" -v outf="$work/findings" -v sumf="$work/summary" '
function emit(f, ln, rule, msg) { nf++; pf[nf] = f; pl[nf] = ln; pr[nf] = rule; pm[nf] = msg }
function die_awk(msg) { print "testtime: error: " msg > "/dev/stderr"; exit 2 }
function is_test(p,    base) {
  if (p ~ /(^|\/)(tests|test|selftest)\//) return 1
  base = p; sub(/^.*\//, "", base); return base ~ /(_test\.|-test\.|^test_.*\.|\.test\.|\.spec\.)/
}
function ext_lang(p,    base, d, k, ext) {
  base = p; sub(/^.*\//, "", base); d = 0
  while ((k = index(substr(base, d + 1), ".")) > 0) d += k
  if (d <= 1) return "?"
  ext = tolower(substr(base, d + 1))
  if (ext ~ /^(js|mjs|cjs|jsx)$/) return "js"
  if (ext == "py") return "py"
  if (ext ~ /^(sh|bash|dash|ksh)$/) return "sh"
  return ""
}
function shebang_lang(s) {
  if (substr(s, 1, 2) != "#!") return ""
  if (s ~ /^#![ \t]*(\/usr\/bin\/env[ \t]+(-S[ \t]+)?)?([^ \t]*\/)?python[0-9.]*([ \t]|$)/) return "py"
  if (s ~ /^#![ \t]*(\/usr\/bin\/env[ \t]+(-S[ \t]+)?)?([^ \t]*\/)?(ba|da|a|k)?sh([ \t]|$)/) return "sh"
  if (s ~ /^#![ \t]*(\/usr\/bin\/env[ \t]+(-S[ \t]+)?)?([^ \t]*\/)?(node|deno|bun)([ \t]|$)/) return "js"
  return ""
}
function read_list(path, is_base,    rc, ln, raw, n, p, k, pf1, pr1) {
  if (path == "") return
  ln = 0; pf1 = ""; pr1 = ""
  while ((rc = (getline raw < path)) > 0) {
    ln++; sub(/\r$/, "", raw); if (raw ~ /^[ \t]*(#|$)/) continue
    n = split(raw, p, "\t")
    if (n != 4 || p[1] == "" || (p[2] != "test-real-clock" && p[2] != "test-sleep") || p[3] !~ /^[0-9]+$/)
      { close(path); die_awk((is_base ? brev ":" lrel : llabel) ":" ln ": corrupt allow list line") }
    k = p[1] "\t" p[2]
    if (is_base) { if (!(k in bcount)) bcount[k] = p[3] + 0; continue }
    if (p[4] ~ /^[ \t]*$/) emit(llabel, ln, "testtime-list", "missing reason for " p[1] " " p[2] ". Add a reason.")
    if (k in seen_key) emit(llabel, ln, "testtime-list", "duplicate entry for " p[1] " " p[2] ". Remove the duplicate.")
    if (pf1 != "" && (p[1] < pf1 || (p[1] == pf1 && p[2] < pr1))) emit(llabel, ln, "testtime-list", "list not sorted at " p[1] " " p[2] ". Sort by FILE then RULE.")
    pf1 = p[1]; pr1 = p[2]
    if (!(k in seen_key)) { seen_key[k] = 1; nlist++; lf[nlist] = p[1]; lr[nlist] = p[2]; lc[nlist] = p[3] + 0; ll[nlist] = ln }
  }
  close(path); if (rc < 0) die_awk("cannot read list file: " path)
}
function strip_hash(s,    i, L, q, c, out) {
  L = length(s); q = ""; out = ""
  for (i = 1; i <= L; i++) {
    c = substr(s, i, 1)
    if (q == sq) { out = out c; if (c == sq) q = "" }
    else if (q == dq) { if (c == "\\" && i < L) { out = out substr(s, i, 2); i++ } else { out = out c; if (c == dq) q = "" } }
    else if (c == "\\" && i < L) { out = out substr(s, i, 2); i++ }
    else if (c == sq || c == dq) { q = c; out = out c }
    else if (c == "#" && (i == 1 || substr(s, i - 1, 1) ~ /[ \t]/)) break
    else out = out c
  }
  return out
}
function regex_ok(out,    t, c) {
  t = out; sub(/[ \t]+$/, "", t); if (t == "") return 1
  c = substr(t, length(t), 1); if (c ~ /[=(\[{,;:!?&|~^+\-*%<>]/) return 1
  return (t ~ /(^|[^A-Za-z0-9_$])(return|throw|case|delete|void|typeof|yield|await|in|instanceof|new|of|else|do)$/)
}
function strip_js(s,    i, L, q, c, nc, out, j, cc, cj) {
  L = length(s); q = ""; out = ""
  for (i = 1; i <= L; i++) {
    c = substr(s, i, 1); nc = (i < L ? substr(s, i + 1, 1) : "")
    if (inblk) { if (c == "*" && nc == "/") { inblk = 0; out = out " "; i++ }; continue }
    if (q != "") { if (c == "\\" && i < L) { out = out substr(s, i, 2); i++ } else { out = out c; if (c == q) q = "" }; continue }
    if (c == "/" && nc == "*") { inblk = 1; i++; continue }
    if (c == "/" && nc == "/" && (i == 1 || substr(s, i - 1, 1) != ":")) break
    if (c == sq || c == dq || c == bt) { q = c; out = out c; continue }
    if (c == "/" && regex_ok(out)) {
      cc = 0
      for (j = i + 1; j <= L; j++) {
        cj = substr(s, j, 1); if (cj == "\\") { j++; continue }
        if (cj == "[") cc = 1; else if (cj == "]") cc = 0; else if (cj == "/" && !cc) break
      }
      if (j <= L) { out = out " "; i = j; while (i < L && substr(s, i + 1, 1) ~ /[A-Za-z]/) i++; continue }
    }
    out = out c
  }
  return out
}
function close_paren(rest,    j, d, cj) {
  d = 1; for (j = 1; j <= length(rest) && d > 0; j++) { cj = substr(rest, j, 1); if (cj == "(") d++; else if (cj == ")") d-- }
  return (d == 0 ? j : 0)
}
function is_js_meth(pre, post) { return (post ~ /^[ \t]*\{/ && pre ~ /(^|[;{}(,]|(^|[^A-Za-z0-9_$])(static|async|get|set))[ \t]*$/) }
function check_js(f, ln, s,    t, p, pre, rest, jp, post, k) {
  if (s ~ /(^|[^A-Za-z0-9_$])performance[ \t]*\??\.[ \t]*now[ \t]*\(/) emit(f, ln, "test-real-clock", "performance.now() reads the real clock. Inject a fake clock.")
  if (s ~ /(^|[^A-Za-z0-9_$])Date[ \t]*\??\.[ \t]*now[ \t]*\(/) emit(f, ln, "test-real-clock", "Date.now() reads the real clock. Inject a fake clock.")
  if (s ~ /(^|[^A-Za-z0-9_$])new[ \t]+Date[ \t]*\([ \t]*\)/) emit(f, ln, "test-real-clock", "new Date() reads the real clock. Pass a fixed time.")
  t = s; while (match(t, /(^|[^A-Za-z0-9_$])new[ \t]+Date/)) {
    rest = substr(t, RSTART + RLENGTH)
    if (rest !~ /^[ \t]*\(/ && rest !~ /^[A-Za-z0-9_$]/) emit(f, ln, "test-real-clock", "new Date without arguments reads the real clock. Pass a fixed time.")
    t = rest
  }
  t = s; pre = ""; while (match(t, /(^|[^A-Za-z0-9_$.])Date[ \t]*\(/)) {
    p = substr(t, RSTART, RLENGTH); k = pre substr(t, 1, RSTART - 1) substr(p, 1, length(p) - 5)
    rest = substr(t, RSTART + RLENGTH); jp = close_paren(rest); post = (jp ? substr(rest, jp) : "")
    if (k !~ /(^|[^A-Za-z0-9_$])(new|function|class)[ \t]+$/ && !is_js_meth(k, post)) emit(f, ln, "test-real-clock", "Date() reads the real clock. Inject a fake clock.")
    pre = pre substr(t, 1, RSTART + RLENGTH - 1); t = rest
  }
  if (s ~ /(^|[^A-Za-z0-9_$])hrtime([^A-Za-z0-9_$]|$)/) emit(f, ln, "test-real-clock", "hrtime reads the real clock. Inject a fake clock.")
  if (s ~ /(^|[^A-Za-z0-9_$])process[ \t]*\.[ \t]*uptime[ \t]*\(/) emit(f, ln, "test-real-clock", "process.uptime() reads the real clock. Inject a fake clock.")
  if (s ~ /(^|[^A-Za-z0-9_$])timeOrigin([^A-Za-z0-9_$]|$)/) emit(f, ln, "test-real-clock", "timeOrigin reads the real clock. Inject a fake clock.")
  t = s; pre = ""; while (match(t, /(^|[^A-Za-z0-9_$])(setTimeout|setInterval)[ \t]*\(/)) {
    k = pre substr(t, 1, RSTART - 1) (substr(t, RSTART, 1) ~ /[^A-Za-z0-9_$]/ ? substr(t, RSTART, 1) : "")
    rest = substr(t, RSTART + RLENGTH); jp = close_paren(rest); post = (jp ? substr(rest, jp) : "")
    if (k ~ /\.[ \t]*$/) {
      if (k ~ /(^|[^A-Za-z0-9_$.])(window|globalThis|self)[ \t]*\.[ \t]*$/) emit(f, ln, "test-sleep", "timer call waits a fixed time. Wait for an event or use waitUntil.")
    } else if (k !~ /(^|[^A-Za-z0-9_$])function[ \t]+$/ && !is_js_meth(k, post)) emit(f, ln, "test-sleep", "timer call waits a fixed time. Wait for an event or use waitUntil.")
    pre = pre substr(t, 1, RSTART + RLENGTH - 1); t = rest
  }
  if (s ~ /(^|[^A-Za-z0-9_$])waitForTimeout[ \t]*\(/) emit(f, ln, "test-sleep", "waitForTimeout() waits a fixed time. Wait for an event or use waitUntil.")
  if (s ~ /timers\/promises/) emit(f, ln, "test-sleep", "timers/promises import waits a fixed time. Wait for an event or use waitUntil.")
  if (s ~ /(^|[^A-Za-z0-9_$])(exec|execSync|spawn|spawnSync|execFile|execFileSync)[ \t]*\(/) {
    if (s ~ /([\047"\0140]|[;&|`][ \t]*)(\/[^ \t\047"]+\/)?sleep([^A-Za-z0-9_-]|$)/) emit(f, ln, "test-sleep", "shell sleep call waits a fixed time. Wait for an event or use waitUntil.")
    if (s ~ /([\047"\0140]|[;&|`][ \t]*)(\/[^ \t\047"]+\/)?date([^A-Za-z0-9_-]|$)/) emit(f, ln, "test-real-clock", "shell date call reads the real clock. Pass a fixed date.")
  }
}
function is_zero_arg(arg,    t) {
  t = arg; gsub(/^[ \t]+|[ \t]+$/, "", t); gsub(/_/, "", t)
  return (t ~ /^[-+]?[0-9]*(\.[0-9]*)?([eE][-+]?[0-9]+)?$/ && t ~ /[0-9]/ && (t + 0) <= 0)
}
function check_py(f, ln, s,    t, rest, jp, names, ni, j, m, x) {
  if (s ~ /(^|[^A-Za-z0-9_])import[ \t]+([^;,]*,[ \t]*)*time[ \t]+as[ \t]+[A-Za-z_]/) emit(f, ln, "test-real-clock", "import time as renames the clock module. Do not rename time.")
  if (s ~ /(^|[^A-Za-z0-9_])import[ \t]+([^;,]*,[ \t]*)*datetime[ \t]+as[ \t]+[A-Za-z_]/) emit(f, ln, "test-real-clock", "import datetime as renames the clock module. Do not rename datetime.")
  if (match(s, /(^|[^A-Za-z0-9_])from[ \t]+(time|datetime|asyncio)[ \t]+import[ \t]+[^;]+/)) {
    rest = substr(s, RSTART, RLENGTH); sub(/^.*from[ \t]+/, "", rest)
    m = substr(rest, 1, index(rest, " ") - 1); sub(/^[^ \t]+[ \t]+import[ \t]+/, "", rest); gsub(/[()]/, "", rest); ni = split(rest, names, ",")
    for (j = 1; j <= ni; j++) {
      x = names[j]; sub(/[ \t]+as[ \t]+.*$/, "", x); gsub(/^[ \t]+|[ \t]+$/, "", x)
      if ((m == "time" || m == "asyncio") && (x == "sleep" || x == "*")) emit(f, ln, "test-sleep", "from " m " import " x " imports sleep. Use wait_until.")
      if (m == "time" && (x ~ /^(time|monotonic|perf_counter|process_time)(_ns)?$/ || x == "*")) emit(f, ln, "test-real-clock", "from time import " x " imports a real clock. Inject a fake clock.")
      if (m == "datetime" && names[j] ~ /(^|[ \t])(datetime|date)[ \t]+as[ \t]+/) emit(f, ln, "test-real-clock", "from datetime import ... as renames datetime. Do not rename it.")
    }
  }
  if (s ~ /(^|[^A-Za-z0-9_.])time[ \t]*\.[ \t]*(time[ \t]*\(|time_ns([^A-Za-z0-9_]|$))/) emit(f, ln, "test-real-clock", "time.time() reads the real clock. Inject a fake clock.")
  if (s ~ /(^|[^A-Za-z0-9_.])time[ \t]*\.[ \t]*(monotonic|perf_counter|process_time)(_ns)?([^A-Za-z0-9_]|$)/) emit(f, ln, "test-real-clock", "time clock call reads the real clock. Inject a fake clock.")
  if (s ~ /(^|[^A-Za-z0-9_])(datetime[ \t]*\.[ \t]*(now|utcnow|today)|(utcnow|today))[ \t]*\(/) emit(f, ln, "test-real-clock", "datetime clock call reads the real clock. Pass a fixed time.")
  t = s; while (match(t, /(^|[^A-Za-z0-9_.])(time|asyncio)[ \t]*\.[ \t]*sleep[ \t]*\(/)) {
    rest = substr(t, RSTART + RLENGTH); jp = close_paren(rest)
    if (!jp || !is_zero_arg(substr(rest, 1, jp - 2))) emit(f, ln, "test-sleep", "sleep call waits a fixed time. Wait for an event or use wait_until.")
    t = rest
  }
  if (s ~ /([\047"]|[;&|`][ \t]*)(\/[^ \t\047"]*\/)?sleep([^A-Za-z0-9_-]|$)/) emit(f, ln, "test-sleep", "sleep program argument waits a fixed time. Wait for an event or use wait_until.")
  if (s ~ /([\047"]|[;&|`][ \t]*)(\/[^ \t\047"]*\/)?date([^A-Za-z0-9_-]|$)/) emit(f, ln, "test-real-clock", "date program reads the real clock. Pass a fixed time.")
}
function date_is_fixed(args,    a, n, i, w, val, qv) {
  n = split(args, a, /[ \t]+/)
  for (i = 1; i <= n; i++) {
    w = a[i]; if (w == "-r" || w ~ /^--reference(=|$)/) return 1
    if (w == "-d" || w == "--date" || w ~ /^-[a-zA-Z]*d$/ || w ~ /^--date=/) {
      if (w ~ /^--date=/) val = substr(w, 8); else if (i < n) val = a[++i]; else return 0
      if (val ~ /^[\047"]/ && val !~ /^[\047"].*[\047"]$/) { qv = substr(val, 1, 1); while (i < n && substr(val, length(val), 1) != qv) val = val " " a[++i] }
      gsub(/^[\047"]|[\047"]$/, "", val)
      if (val == "" || val ~ /^[-+]/ || tolower(val) ~ /(^|[^a-z])(now|today|yesterday|tomorrow|ago)([^a-z]|$)/) return 0
      return (val ~ /^@[0-9]+$/ || val ~ /[0-9][0-9][0-9][0-9]-[0-9][0-9]-[0-9][0-9]/)
    }
  }
  return 0
}
function check_sh(f, ln, s,    i, L, c, nc, cmdpos, skip_n, wait_to, start, tok, w, args) {
  if (s ~ /(^|[^A-Za-z0-9_])(SECONDS|EPOCHREALTIME|EPOCHSECONDS)([^A-Za-z0-9_]|$)/) emit(f, ln, "test-real-clock", "shell clock variable reads the real clock. Count steps instead.")
  L = length(s); i = 1; cmdpos = 1; skip_n = 0; wait_to = 0
  while (i <= L) {
    c = substr(s, i, 1); nc = (i < L ? substr(s, i + 1, 1) : "")
    if (c == "\\" && i < L) { i += 2; continue }
    if (c == " " || c == "\t" || c == sq || c == dq) { i++; continue }
    if (c ~ /[;|&({`]/ || (c == "$" && nc == "(")) { cmdpos = 1; wait_to = 0; skip_n = 0; i += (c == "$" ? 2 : 1); continue }
    if (c == ")" || c == "}") { i++; continue }
    start = i; while (i <= L) { c = substr(s, i, 1); if (c == "\\" && i < L) { i += 2; continue }; if (c ~ /[ \t;|&()`{}\047"]/) break; i++ }
    tok = substr(s, start, i - start); if (tok == "") { i++; continue }
    if (wait_to) { if (tok ~ /^-/) { if (tok ~ /^-(s|k)$/) skip_n = 1; continue }; wait_to = 0; continue }
    if (skip_n > 0) { skip_n--; continue }
    if (!cmdpos || tok ~ /^[A-Za-z_][A-Za-z0-9_]*\+?=/) continue
    w = tok; sub(/^.*\//, "", w)
    if (w ~ /^(if|elif|then|else|fi|while|until|do|done|!|time|coproc|exec|command|builtin|nohup|setsid|sudo|env|nice|stdbuf|eval)$/) continue
    if (w == "timeout") { wait_to = 1; continue }
    if (w ~ /^(ba|da|a|k)?sh$/ && match(substr(s, i), /^[ \t]+-[a-z]*c[ \t]+/)) { i += RLENGTH; cmdpos = 1; continue }
    if (w == "sleep") { emit(f, ln, "test-sleep", "sleep command waits a fixed time. Wait for an event or use wait_until."); cmdpos = 0; continue }
    if (w == "date") {
      args = substr(s, i); if (match(args, /\|\||&&|[;|&)`]/)) args = substr(args, 1, RSTART - 1)
      if (!date_is_fixed(args)) emit(f, ln, "test-real-clock", "date without a fixed -d or -r reads the real clock. Pass a fixed date.")
    }
    cmdpos = 0
  }
}
function check_line(lang, rel, ln, raw,    s) {
  if (lang == "js") {
    if (inblk && index(raw, "*/") == 0) return
    if (raw !~ /(performance|Date|hrtime|uptime|timeOrigin|setTimeout|setInterval|waitForTimeout|timers\/promises|exec|spawn)/) { if (!(!inblk && index(raw, "/*") == 0)) strip_js(raw); return }
    s = (!inblk && index(raw, "/") == 0 ? raw : strip_js(raw)); if (s != "") check_js(rel, ln, s); return
  }
  if (lang == "py") { if (raw !~ /(time|datetime|asyncio|utcnow|today|sleep|date)/) return; s = (index(raw, "#") == 0 ? raw : strip_hash(raw)); if (s != "") check_py(rel, ln, s); return }
  if (raw !~ /(SECONDS|EPOCH|sleep|date)/) return; s = (index(raw, "#") == 0 ? raw : strip_hash(raw)); if (s != "") check_sh(rel, ln, s)
}
function scan_file(rel, lang,    path, rc, ln, raw) {
  path = root "/" rel; ln = 0; inblk = 0
  if (lang == "?") {
    rc = (getline raw < path); if (rc < 0) { print rel >> errf; close(path); return }; if (rc == 0) { close(path); return }
    lang = shebang_lang(raw); if (lang == "") { close(path); return }; ln = 1; check_line(lang, rel, ln, raw)
  }
  scanned[rel] = lang
  while ((rc = (getline raw < path)) > 0) { ln++; check_line(lang, rel, ln, raw) }
  close(path); if (rc < 0) print rel >> errf
}
BEGIN {
  sq = sprintf("%c", 39); dq = sprintf("%c", 34); bt = sprintf("%c", 96); nf = 0; nlist = 0; nt = 0
  while ((rc = (getline rel < flist)) > 0) {
    if (rel == "") continue; in_repo[rel] = 1
    if (is_test(rel)) { lg = ext_lang(rel); if (lg != "") { nt++; tfile[nt] = rel; tlang[nt] = lg } }
  }
  close(flist); if (rc < 0) die_awk("cannot read file list")
  read_list(lfile, 0); if (bfile != "") read_list(bfile, 1)
  for (i = 1; i <= nt; i++) scan_file(tfile[i], tlang[i])
  for (i = 1; i <= nf; i++) if (pr[i] != "testtime-list") fcount[pf[i] "\t" pr[i]]++
  for (i = 1; i <= nlist; i++) {
    k = lf[i] "\t" lr[i]; allow[k] = lc[i]
    if (!(lf[i] in in_repo)) emit(llabel, ll[i], "testtime-list", "file " lf[i] " does not exist. Remove the entry.")
    if (bfile != "") {
      if (!(k in bcount)) emit(llabel, ll[i], "testtime-list", "entry added vs base " brev " for " lf[i] " " lr[i] " (count " lc[i] "). Remove it.")
      else if (lc[i] > bcount[k]) emit(llabel, ll[i], "testtime-list", "count grown vs base " brev " for " lf[i] " " lr[i] " (" bcount[k] " -> " lc[i] "). Lower it to " bcount[k] ".")
    }
    if ((lf[i] in scanned) && (fcount[k] + 0) < lc[i]) emit(llabel, ll[i], "testtime-list", "count below list for " lf[i] " " lr[i] " (found " (fcount[k] + 0) ", listed " lc[i] "). Take the line down.")
  }
  nc = 0; ns = 0; nl = 0; kept = 0
  for (i = 1; i <= nf; i++) {
    k = pf[i] "\t" pr[i]
    if (pr[i] != "testtime-list" && (k in allow) && (fcount[k] + 0) <= allow[k]) continue
    kept++; if (pr[i] == "test-real-clock") nc++; else if (pr[i] == "test-sleep") ns++; else nl++
    print pf[i] "\t" pl[i] "\t" pr[i] "\t" pm[i] > outf
  }
  close(outf); printf "testtime: %d findings (test-real-clock=%d, test-sleep=%d, testtime-list=%d)\n", kept, nc, ns, nl > sumf
  close(sumf); exit (kept > 0 ? 1 : 0)
}'
awk_rc=$?; [ "$awk_rc" -ne 2 ] || exit 2
if [ -s "$work/err" ]; then
  while IFS= read -r rel; do [ -d "$root_abs/$rel" ] || { [ ! -e "$root_abs/$rel" ] && [ ! -L "$root_abs/$rel" ]; } || die "cannot read $rel"; done <"$work/err"
fi
[ ! -s "$work/findings" ] || LC_ALL=C sort -t$'\t' -k1,1 -k2,2n -k3,3 -k4,4 "$work/findings" | awk -F'\t' '{ print $1 ":" $2 ": " $3 ": " $4 }'
[ "$base_missing" = 0 ] || echo "base $base_rev has no $list_rel; first list accepted"
cat "$work/summary"; exit "$awk_rc"
