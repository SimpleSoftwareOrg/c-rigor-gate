# tools/links_written.awk BUCK...: the labels of the product that stand in each build file, for tools/links.sh: package, label, and
# `shared` when it stands in a list of its own (`NAME = [...]`) that several targets may take, else `own`.
function label(text) {
  if (text ~ /^:/) return "//" package text
  if (text !~ /:/) return text ":" substr(text, match(text, /[^\/]*$/))
  return text
}
FNR == 1 { place = "own"; package = FILENAME; sub(/^[.]\//, "", package); sub(/\/*BUCK([.]v2)?$/, "", package) }
/^[^ \t#\])]/ { place = /^[A-Za-z_][A-Za-z0-9_]* *[+]?=/ ? "shared" : "own" }
{
  line = $0
  while (match(line, /"(\/\/|:)[^" \t]*"/)) {
    print package "\t" label(substr(line, RSTART + 1, RLENGTH - 2)) "\t" place
    line = substr(line, RSTART + RLENGTH)
  }
}
