# tools/buildfiles.awk: what the BUCK files call and load (tools/buildfiles.sh, docs/buildfiles.md). First input: the rows of the product's list; then the
# BUCK files. -v macros: the gate's macros, blank between them. It reads words, texts and signs, so a name in a text or a comment is no call.
BEGIN { FS = "\t"; split(macros, list, " "); for (i in list) own[list[i]] = 1; own["glob"] = own["load"] = 1 }
NR == FNR {
  if ($0 == "" || $0 ~ /^#/) next
  if (NF != 4 || $1 !~ /^(call|load|file|folder)$/ || $2 == "" || $3 == "" || $4 == "") { print "broken\t" FNR; next }
  if ($1 == "call" || $1 == "load") { rows++; kind[rows] = $1; name[rows] = $2; place[rows] = $3 }
  next
}
FNR == 1 { before = bare = ""; loading = inside = depth = 0 }
{ line = $0; sub(/\r$/, "", line); if (line ~ /\r/) say("unread", "a line with a CR inside"); while (line != "") take() }
function say(rule, text) { print "finding\t" FILENAME ":" FNR ": " rule ": " text }
function allowed(what, word,    i, found) {
  for (i = 1; i <= rows; i++)
    if (kind[i] == what && name[i] == word && (place[i] == "*" || index(FILENAME, place[i] "/") == 1)) {
      print "used\t" what "\t" word "\t" place[i]; found = 1
    }
  return found
}
function macro(word,    i) { # a name that only a call may use: given another meaning, it would hide what is called
  if (word in own) return 1
  for (i = 1; i <= rows; i++) if (kind[i] == "call" && name[i] == word) return 1
}
function take(    word, sign) {
  if (match(line, /^[ \t\\]+/)) { line = substr(line, RLENGTH + 1); return }
  if (line ~ /^#/) { line = ""; return }
  if (bare != "" && line !~ /^\(/) say("bad-statement", "uses " bare " and does not call it")
  bare = ""
  if (match(line, /^[0-9]+([.][0-9]*)?/)) { line = substr(line, RLENGTH + 1); before = "number"; return }
  if (line ~ /^("""|''')/) { say("unread", "a text of several lines"); line = ""; return }
  if (match(line, /^"([^"\\]|\\.)*"/) || match(line, /^'([^'\\]|\\.)*'/)) {
    word = substr(line, 2, RLENGTH - 2); line = substr(line, RLENGTH + 1)
    if (loading && word != "@gate//rules:c.bzl" && !allowed("load", word)) say("bad-load", "loads " word)
    if (loading) of_gate = word == "@gate//rules:c.bzl"
    loading = 0; before = "text"; return
  }
  if (line ~ /^["']/) { say("unread", "a text without an end"); line = ""; return }
  if (match(line, /^[A-Za-z_][A-Za-z_0-9]*/)) {
    word = substr(line, 1, RLENGTH); line = substr(line, RLENGTH + 1)
    if (word == "native" || word == "def" || word == "lambda") say("bad-statement", word)
    if (loading) { say("bad-load", "loads something that is no text"); loading = 0 }
    called = word; method = before == "."; before = "name"
    if (!method && !inside && macro(word)) bare = word
    return
  }
  sign = substr(line, 1, 1); line = substr(line, 2)
  if (sign == "(" && before == "name" && called !~ /^(in|if|else|for|and|or|not)$/) {
    if (!method && !(called in own) && !allowed("call", called)) say("bad-call", "calls " called)
    loading = called == "load" && !method
    if (loading) inside = depth + 1
  } else if (sign == "(" && (before == ")" || before == "]")) say("bad-call", "calls something without a name")
  if (sign == "(") depth++
  if (sign == ")") { depth--; if (inside > depth) inside = 0 }
  if (sign == "=" && inside && of_gate) say("bad-load", "gives a macro of the gate another name")
  before = sign
}
