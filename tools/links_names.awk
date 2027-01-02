# tools/links_names.awk FILE...: for tools/links.sh, every word of each C file (FILE, word, NAME), and of a .c file the names that it defines
# outside of functions and not as static (FILE, defines, NAME). It reads lines and not C: a word of a comment counts too, so a use is never missed.
FNR == 1 { split("", seen) }
{
  line = $0
  while (match(line, /[A-Za-z_][A-Za-z0-9_]*/)) {
    name = substr(line, RSTART, RLENGTH); line = substr(line, RSTART + RLENGTH)
    if (!(name in seen)) { seen[name] = 1; print FILENAME "\tword\t" name }
  }
}
FILENAME ~ /[.]c$/ && /^[A-Za-z_]/ && !/^(static|typedef|extern)[ \t]/ && !/^[A-Za-z_]+:/ {
  line = $0
  while (match(line, /[A-Za-z_][A-Za-z0-9_]*[ \t]*[(\[=;{]/)) {
    name = substr(line, RSTART, RLENGTH); line = substr(line, RSTART + RLENGTH)
    sub(/[ \t]*[(\[=;{]$/, "", name)
    if (name !~ /^(__attribute__|_Alignas|_Static_assert|struct|union|enum|const)$/) { print FILENAME "\tdefines\t" name; if (line !~ /^\(/) break }
  }
}
