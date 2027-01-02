# tools/links_names.awk FILE...: for tools/links.sh, every word in the code of each C file (FILE, word, NAME), and of a .c file the names that it
# defines outside of functions and not as static (FILE, defines, NAME). With links_text.awk. It reads lines and not C: a word in a text counts too, and
# what a macro defines is not seen.
FNR == 1 { split("", seen); typed = 0 }
{
  line = text = code()
  while (match(line, /[A-Za-z_][A-Za-z0-9_]*/)) {
    name = substr(line, RSTART, RLENGTH); line = substr(line, RSTART + RLENGTH)
    if (!(name in seen)) { seen[name] = 1; print FILENAME "\tword\t" name }
  }
}
function after_type(text) { # what follows a type or an assertion that stands before the definition: `enum { A, B } want = B;`
  if (text ~ /^[A-Za-z_]/) typed = text ~ /^(static|typedef)[ \t]/
  sub(/^_Static_assert[ \t]*[(].*[)];[ \t]*/, "", text)
  sub(/^(enum|struct|union)[^(={]*[{][^}]*[}][ \t;]*/, "", text)
  if (!typed) sub(/^[}][ \t]*/, "", text) # the last line of a type that began above
  return text
}
function defines(text) { # does this line, which begins in the first column, define something for others
  if (text ~ /^(static|typedef|_Static_assert)[ \t(]/ || text ~ /^(enum|struct|union)[^(=]*[{]/) return 0
  return text ~ /^[A-Za-z_]/ && text !~ /^extern[ \t][^=]*$/ && text !~ /^[A-Za-z_]+:/
}
FILENAME ~ /[.]c$/ && defines(text = after_type(text)) {
  while (match(text, /[A-Za-z_][A-Za-z0-9_]*[ \t]*[(\[=;{,]/)) {
    name = substr(text, RSTART, RLENGTH); text = substr(text, RSTART + RLENGTH); sign = substr(name, length(name))
    sub(/[ \t]*[(\[=;{,]$/, "", name)
    if (name ~ /^(__attribute__|_Alignas|_Static_assert|struct|union|enum|const)$/) continue
    print FILENAME "\tdefines\t" name
    if (sign == "=") { if (!sub(/^[^,({]*,/, "", text)) break } # the next one of `int one = 1, two = 2;`
    else if (sign != ",") break
  }
}
