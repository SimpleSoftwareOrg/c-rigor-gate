# tools/links_names.awk FILE...: for tools/links.sh, every word in the code of each C file (FILE, word, NAME), and of a .c file the names that it
# defines outside of functions and not as static (FILE, defines, NAME). With links_text.awk. It reads lines and not C: a word in a text counts too, and
# what a macro defines is not seen.
FNR == 1 { split("", seen) }
{
  line = text = code()
  while (match(line, /[A-Za-z_][A-Za-z0-9_]*/)) {
    name = substr(line, RSTART, RLENGTH); line = substr(line, RSTART + RLENGTH)
    if (!(name in seen)) { seen[name] = 1; print FILENAME "\tword\t" name }
  }
}
FILENAME ~ /[.]c$/ && text ~ /^[A-Za-z_]/ && text !~ /^(static|typedef)[ \t]/ && text !~ /^extern[ \t][^=]*$/ && text !~ /^[A-Za-z_]+:/ {
  while (match(text, /[A-Za-z_][A-Za-z0-9_]*[ \t]*[(\[=;{,]/)) {
    name = substr(text, RSTART, RLENGTH); text = substr(text, RSTART + RLENGTH); sign = substr(name, length(name))
    sub(/[ \t]*[(\[=;{,]$/, "", name)
    if (name ~ /^(__attribute__|_Alignas|_Static_assert|struct|union|enum|const)$/) continue
    print FILENAME "\tdefines\t" name
    if (sign != ",") break
  }
}
