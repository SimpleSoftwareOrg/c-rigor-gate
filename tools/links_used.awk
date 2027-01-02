# tools/links_used.awk: for tools/links.sh, which of the asked pairs (target, dependency) use a name: a word of the target is defined by the dependency,
# or the dependency defines something that its own headers do not name, as `main` or a function that stands in for one of the system: the linker takes that.
part == "asked" { pairs[++count] = $0; asker[$1] = 1; asked[$2] = 1; next }
part == "targets" && $2 ~ /^(source|private|header)$/ {
  if ($1 in asker) askers[$3] = askers[$3] $1 "\n"
  if ($1 in asked) { if ($2 == "source") givers[$3] = givers[$3] $1 "\n"; else shows[$3] = shows[$3] $1 "\n" }
  next
}
part == "names" && $2 == "word" {
  if ($1 in askers) { many = split(askers[$1], who, "\n"); for (at = 1; at < many; at++) word[who[at], $3] = 1 }
  if ($1 in shows) { many = split(shows[$1], who, "\n"); for (at = 1; at < many; at++) shown[who[at], $3] = 1 }
}
part == "names" && $2 == "defines" && ($1 in givers) {
  many = split(givers[$1], who, "\n"); for (at = 1; at < many; at++) defined[who[at]] = defined[who[at]] $3 "\n"
}
END {
  for (pair = 1; pair <= count; pair++) {
    split(pairs[pair], two, "\t"); many = split(defined[two[2]], name, "\n"); used = 0
    for (at = 1; at < many && !used; at++) used = ((two[1], name[at]) in word) || !((two[2], name[at]) in shown)
    if (used) print pairs[pair]
  }
}
