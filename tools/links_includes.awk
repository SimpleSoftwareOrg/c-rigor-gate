# tools/links_includes.awk FILE...: for tools/links.sh, each file and the name in each #include line of it, in quotes or in <>, a tab between them.
# With links_text.awk. A name that a macro writes is not read.
FNR == 1 { held = ""; comment = 0 }
!comment && held == "" && !/#|\/[*]|\\\r?$/ { next } # most lines: no include, and no comment or joined line begins
{
  line = code()
  if (line !~ /^[ \t]*#[ \t]*include[ \t]*("[^"]+"|<[^>]+>)/) next
  sub(/^[ \t]*#[ \t]*include[ \t]*["<]/, "", line); sub(/[">].*/, "", line)
  print FILENAME "\t" line
}
