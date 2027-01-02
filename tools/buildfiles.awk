# tools/buildfiles.awk: what the BUCK files call and load (tools/buildfiles.sh, docs/buildfiles.md). First input: the rows of the product's list; then the
# BUCK files. -v macros: the gate's macros, blank between them. It reads words, texts and signs, so a name in a text or a comment is no call.
BEGIN { FS = "\t"; split(macros, list, " "); for (i in list) own[list[i]] = 1; own["glob"] = own["load"] = 1 }
NR == FNR {
  if ($0 == "" || $0 ~ /^#/) next
  if (NF != 4 || $1 !~ /^(call|load|file|folder)$/ || $2 == "" || $3 == "" || $4 == "") { print "broken\t" FNR; next }
  if ($1 == "call" || $1 == "load") { rows++; kind[rows] = $1; name[rows] = $2; place[rows] = $3 }
  next
}
FNR == 1 { before = ""; loading = 0 }
{ line = $0; sub(/\r$/, "", line); while (line != "") take() }
function say(rule, text) { print "finding\t" FILENAME ":" FNR ": " rule ": " text }
function allowed(what, word,    i, found) {
  for (i = 1; i <= rows; i++)
    if (kind[i] == what && name[i] == word && (place[i] == "*" || index(FILENAME, place[i] "/") == 1)) {
      print "used\t" what "\t" word "\t" place[i]; found = 1
    }
  return found
}
function take(    word, sign) {
  if (match(line, /^[ \t\\]+/)) { line = substr(line, RLENGTH + 1); return }
  if (line ~ /^#/) { line = ""; return }
  if (line ~ /^("""|''')/) { say("unread", "a text of several lines"); line = ""; return }
  if (match(line, /^"([^"\\]|\\.)*"/) || match(line, /^'([^'\\]|\\.)*'/)) {
    word = substr(line, 2, RLENGTH - 2); line = substr(line, RLENGTH + 1)
    if (loading && word != "@gate//rules:c.bzl" && !allowed("load", word)) say("bad-load", "loads " word)
    loading = 0; before = "text"; return
  }
  if (line ~ /^["']/) { say("unread", "a text without an end"); line = ""; return }
  if (match(line, /^[A-Za-z_][A-Za-z_0-9]*/)) {
    word = substr(line, 1, RLENGTH); line = substr(line, RLENGTH + 1)
    if (word == "native" || word == "def" || word == "lambda") say("bad-statement", word)
    if (loading) { say("bad-load", "loads something that is no text"); loading = 0 }
    called = word; method = before == "."; before = "name"; return
  }
  sign = substr(line, 1, 1); line = substr(line, 2)
  if (sign == "(" && before == "name" && called !~ /^(in|if|else|for|and|or|not)$/) {
    if (!method && !(called in own) && !allowed("call", called)) say("bad-call", "calls " called)
    loading = called == "load" && !method
  } else if (sign == "(" && (before == ")" || before == "]")) say("bad-call", "calls something without a name")
  before = sign
}
