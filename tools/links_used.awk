# tools/links_used.awk: for tools/links.sh, which of the asked pairs (target, dependency) use a name. `used`: the target names what the dependency defines,
# or the dependency defines something that its own headers do not name, as `main` or a function that stands in for one of the system: the linker takes that.
# For a program without such a use: `wants` with the pair, and `part` with the dependency and each target that the program links. Read again with the names
# of those parts and linked=1, it prints each pair where a part names what the dependency defines and does not link the dependency itself.
function walk(from,    at, next_at, label) { # every target that `from` links, itself too, into linked_by[from, ...]
  if ((from, from) in linked_by) return
  linked_by[from, from] = 1; order[1] = from; length_of = 1
  for (next_at = 1; next_at <= length_of; next_at++) {
    label = order[next_at]
    for (at = 1; at <= deps[label]; at++) {
      if ((from, dep[label, at]) in linked_by) continue
      linked_by[from, dep[label, at]] = 1; order[++length_of] = dep[label, at]
    }
  }
}
function names_it(target, dependency,    at, many, name) { # does target name what dependency defines
  many = split(defined[dependency], name, "\n")
  for (at = 1; at < many; at++) if ((target, name[at]) in word) return 1
  return 0
}
function hidden(dependency,    at, many, name) {
  many = split(defined[dependency], name, "\n")
  for (at = 1; at < many; at++) if (!((dependency, name[at]) in shown)) return 1
  return 0
}
function open_parts(dependency,    at, one, many, each, name, names, who) { # those that name what dependency defines and do not link it, a line each
  if (dependency in parts_of) return
  many = split(defined[dependency], name, "\n"); names = ""
  for (at = 1; at < many; at++) {
    each = split(namers[name[at]], who, "\n")
    for (one = 1; one < each; one++) { walk(who[one]); if (!((who[one], dependency) in linked_by)) names = names who[one] "\n" }
  }
  parts_of[dependency] = names
}
function linked_use(target, dependency,    at, many, who) {
  open_parts(dependency); if (parts_of[dependency] == "") return 0
  walk(target); many = split(parts_of[dependency], who, "\n")
  for (at = 1; at < many; at++) if ((target, who[at]) in linked_by) return 1
  return 0
}
part == "asked" { pairs[++count] = $0; asker[$1] = 1; asked[$2] = 1; next }
part == "targets" && $2 == "type" { type[$1] = $3; next }
part == "targets" && ($2 == "deps" || $2 == "exported_deps") { dep[$1, ++deps[$1]] = $3; next }
part == "targets" && $2 ~ /^(source|private|header)$/ {
  askers[$3] = askers[$3] $1 "\n"
  if ($1 in asked) { if ($2 == "source") givers[$3] = givers[$3] $1 "\n"; else shows[$3] = shows[$3] $1 "\n" }
  next
}
part == "names" && $2 == "word" {
  many = split(askers[$1], who, "\n")
  for (at = 1; at < many; at++) {
    if (!linked) word[who[at], $3] = 1
    else if ($1 ~ /[.]c$/ && !((who[at], $3) in word)) { word[who[at], $3] = 1; namers[$3] = namers[$3] who[at] "\n" } # a header only declares
  }
  if ($1 in shows) { many = split(shows[$1], who, "\n"); for (at = 1; at < many; at++) shown[who[at], $3] = 1 }
}
part == "names" && $2 == "defines" && ($1 in givers) {
  many = split(givers[$1], who, "\n"); for (at = 1; at < many; at++) defined[who[at]] = defined[who[at]] $3 "\n"
}
END {
  for (pair = 1; pair <= count; pair++) {
    split(pairs[pair], two, "\t")
    if (linked) { if (linked_use(two[1], two[2])) print pairs[pair]; continue }
    if (names_it(two[1], two[2]) || hidden(two[2])) { print "used\t" pairs[pair]; continue }
    if (type[two[1]] == "cxx_library" || defined[two[2]] == "") continue
    print "wants\t" pairs[pair]; needed[two[1]] = needed[two[2]] = 1
  }
  for (target in needed) walk(target)
  for (pair in linked_by) { split(pair, two, SUBSEP); if (!(two[2] in said)) { said[two[2]] = 1; print "part\t" two[2] } }
}
