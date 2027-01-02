# tools/links_text.awk: for links_includes.awk and links_names.awk, code(): the C of the line that was read, a joined line as one, without its comments.
function code(    line, out, at, slash, quote) {
  if (FNR == 1) { held = ""; comment = 0 }
  line = held $0; held = ""; out = ""
  sub(/\r$/, "", line)
  if (line ~ /\\$/) { held = substr(line, 1, length(line) - 1); return "" }
  if (!comment && !index(line, "/")) return line
  while (line != "") {
    if (comment) {
      at = index(line, "*/"); if (!at) break
      comment = 0; line = substr(line, at + 2); out = out " "; continue
    }
    at = index(line, "/*"); slash = index(line, "//"); quote = index(line, "\"")
    if (quote && (!at || quote < at) && (!slash || quote < slash)) { # a text: its slashes start no comment
      out = out substr(line, 1, quote); line = substr(line, quote + 1)
      if (match(line, /^([^"\\]|\\.)*"/)) { out = out substr(line, 1, RLENGTH); line = substr(line, RLENGTH + 1) } else { out = out line; line = "" }
    } else if (slash && (!at || slash < at)) { out = out substr(line, 1, slash - 1); line = "" }
    else if (at) { out = out substr(line, 1, at - 1); line = substr(line, at + 2); comment = 1 }
    else { out = out line; line = "" }
  }
  return out
}
