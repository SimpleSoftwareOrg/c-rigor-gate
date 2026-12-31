# The judge of tools/testtime.sh. Input files, in order: words=1 the table, words=2 the allow list, words=3 "LANGUAGE TAB PATH" lines.
# One pass: a line loses its comment, then what a `free` pattern matches, and every match of a `find` pattern that is left is one place.
function refuse(text) { print "testtime: error: " text > "/dev/stderr"; failed = 1; exit 2 }
function say(place, rule, text) { print place ": " rule ": " text; findings++ }
# A block comment counts only when it begins its line; what follows its end is judged.
function after_block(line,    end) {
  if (!block && line !~ /^[ \t]*[/][*]/) return line
  if (!block) sub(/^[ \t]*[/][*]/, "", line)
  end = index(line, "*/"); block = !end
  return end ? substr(line, end + 2) : ""
}
function code_of(line, lang) {
  if (line ~ (lang == "js" ? "^[ \t]*//" : "^[ \t]*#")) return ""
  sub(lang == "js" ? "[ \t;]//[^\"'`]*$" : "[ \t]#[^\"'`$]*$", "", line)
  return line
}
function applies(row, lang) { return langs[row] == "all" || index("," langs[row] ",", "," lang ",") > 0 }
function count_row(row, text, place,    n) {
  while (match(text, pattern[row])) {
    n++; places[++place_count] = place; rule_at[place_count] = kind[row]; text_at[place_count] = advice[row]
    text = substr(text, RSTART + (RLENGTH > 1 ? RLENGTH - 1 : 1))
  }
  return n + 0
}
function scan_line(path, number, line, lang,    row) {
  if (length(line) > 200000) refuse(path ":" number ": the line is too long to be judged")
  if (lang == "js") line = after_block(line)
  if (line !~ /[Nn]ow|today|Date|date|time[ ]*([.]|rs|Origin|as |import)|times|hrtime|uptime|monotonic|perf_counter|sleep|SECONDS|EPOCH|setTimeout|setInterval|ForTimeout|[.]wait|read .*-|[)]T/) return # no word of the table
  sub(/\r$/, "", line)
  line = code_of(line, lang)
  for (row = 1; row <= rows && line != ""; row++) {
    if (!applies(row, lang)) continue
    if (kind[row] == "free") gsub(pattern[row], "~", line)
    else found[path "\t" kind[row]] += count_row(row, line, path ":" number)
  }
}
function scan_file(path, lang,    line, number, got) {
  place_count = 0; block = 0
  while ((got = (getline line < path)) > 0) scan_line(path, ++number, line, lang)
  if (got < 0) refuse("cannot read " path)
  if (block) refuse(path ": a comment without an end")
  close(path)
  judge(path, "test-real-clock"); judge(path, "test-sleep")
}
function judge(path, rule,    key, i) {
  key = path "\t" rule; judged[key] = 1
  if (found[key] + 0 == allowed[key] + 0) return
  if (found[key] + 0 < allowed[key]) { say(path, "testtime-list", "the list allows " allowed[key] " " rule ", found " found[key] + 0 ". Lower the count or take the line down."); return }
  for (i = 1; i <= place_count; i++) if (rule_at[i] == rule) say(places[i], rule, text_at[i])
}
BEGIN { FS = "\t" }
/^#/ || /^[ \t]*$/ { next }
words == 1 {
  if (NF != 4 || $2 !~ /^(free|test-real-clock|test-sleep)$/) refuse(FILENAME ":" FNR ": not LANGUAGES, KIND, PATTERN, ADVICE")
  langs[++rows] = $1; kind[rows] = $2; pattern[rows] = $3; advice[rows] = $4; next
}
words == 2 {
  if (NF != 4 || $2 !~ /^(test-real-clock|test-sleep)$/ || $3 !~ /^[1-9][0-9]*$/ || $4 !~ /[^ \t\r]/) refuse(FILENAME ":" FNR ": not FILE, RULE, COUNT, REASON")
  if (($1 "\t" $2) in allowed) refuse(FILENAME ":" FNR ": " $1 " stands there twice")
  allowed[$1 "\t" $2] = $3; next
}
{ scan_file($2, $1) }
END {
  if (failed) exit 2
  if (!rows) { print "testtime: error: the table is empty" > "/dev/stderr"; exit 2 }
  for (key in allowed) if (!(key in judged)) { split(key, part, "\t"); say(part[1], "testtime-list", "the list names it, but it is no test file here. Take the line down.") }
  print "testtime: " findings + 0 " findings"
  exit findings > 0
}
