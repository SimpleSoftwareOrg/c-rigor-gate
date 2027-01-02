# tools/links.awk: the judge of tools/links.sh. Parts: files (that are here), targets, includes (FILE, name), written (links_written.awk), used (pairs of
# links_used.awk). With asks=1 it prints only the pairs (target, dependency) that no include explains; else the findings and a last line with the counts.
function package_of(label) { return substr(label, 3, index(label, ":") - 3) }
function folder(file) { return file ~ /\// ? substr(file, 1, match(file, /[^\/]*$/) - 2) : "" }
function plain(path,    parts, at, count, kept, out) { # without . and ..
  count = split(path, parts, "/"); kept = 0
  for (at = 1; at <= count; at++) {
    if (parts[at] == "" || parts[at] == ".") continue
    if (parts[at] == ".." && kept > 0) kept--
    else out[++kept] = parts[at]
  }
  path = out[1]; for (at = 2; at <= kept; at++) path = path "/" out[at]
  return path
}
function found(rule, target, text) { findings++; print (package_of(target) == "" ? "" : package_of(target) "/") "BUCK: " rule ": " target " " text }
function offer(label,    at) { # what a target that depends on label gets with it
  if (label in offered) return
  offered[label] = 1; if (!(label in type)) unknown = 1 # an alias, or what is no C: who knows what it offers
  for (at = 1; at <= exports[label]; at++) offer(export_of[label, at])
}
function place_of(name, file, target,    here) { # the file that an include means: beside the file, from the top, or from the package
  if (sub(/^</, "", name)) return plain(name) # only from the top
  here = plain(folder(file) "/" name); if ((here in present) || (here in built)) return here
  here = plain(name)
  return (here in present) || (here in built) ? here : plain(package_of(target) "/" name)
}
function inner(file, target) { return index(file, package_of(target) "/src/") == 1 || (package_of(target) == "" && file ~ /^src\//) }
function needs(target, here) { # a public header of target shows the file here
  if (((target, here) in own_header) || ((target, here) in wanted)) return
  wanted[target, here] = 1; want[target, ++wants[target]] = here
}
function reach(target, file, owner, public,    at, here, one, count, each) { # an inner header of another target: who includes it needs what it includes
  if (!inner(file, owner) || ((target, file, public) in reached)) return
  reached[target, file, public] = 1
  for (at = 1; at <= includes[file]; at++) {
    here = place_of(include_of[file, at], file, owner); if (!(here in owners)) continue
    count = split(owners[here], each, "\n") - 1
    for (one = 1; one <= count; one++) { used[target, each[one]] = 1; if (public) shown[target, each[one]] = 1; reach(target, here, each[one], public) }
    if (public) needs(target, here)
  }
}
function read_includes(target, file, public,    at, here, owner, count, each) {
  if ((target, file, public) in read) return
  read[target, file, public] = 1
  for (at = 1; at <= includes[file]; at++) {
    here = place_of(include_of[file, at], file, target)
    if (!(here in owners)) { if (here in present) read_includes(target, here, public); continue } # no library offers it: a part of who includes it
    gets[target, ++got[target]] = here; count = split(owners[here], each, "\n") - 1
    for (owner = 1; owner <= count; owner++) reach(target, here, each[owner], public)
    for (owner = 1; owner <= count; owner++) { used[target, each[owner]] = 1; if (public) shown[target, each[owner]] = 1 }
    if (public) needs(target, here)
  }
}
function missing_exports(target,    at, here, count, each, owner, ok, names) {
  split("", offered); unknown = 0; offer(target); if (unknown) return
  for (at = 1; at <= wants[target]; at++) {
    here = want[target, at]; count = split(owners[here], each, "\n") - 1; ok = 0; names = ""
    for (owner = 1; owner <= count; owner++) { if (each[owner] in offered) ok = 1; names = names (owner > 1 ? " or " : "") each[owner] }
    if (ok) continue
    found("missing-export", target, "shows " here " in a public header and does not offer it on: exported_deps needs " names)
    for (owner = 1; owner <= count; owner++) { offer(each[owner]); advised[target, ++advice[target]] = each[owner] }
  }
}
function missing_deps(target,    at, one, here, count, each, ok, names, said) { # what the target includes and nobody hands it
  split("", offered); unknown = 0; offer(target); for (at = 1; at <= deps[target]; at++) offer(dep_of[target, at])
  if (unknown) return
  for (at = 1; at <= advice[target]; at++) offer(advised[target, at]) # missing-export names it already, and its place hands it to the target too
  split("", said)
  for (at = 1; at <= got[target]; at++) {
    here = gets[target, at]; count = split(owners[here], each, "\n") - 1; ok = 0; names = ""
    for (one = 1; one <= count; one++) { if (each[one] in offered) ok = 1; names = names (one > 1 ? " or " : "") each[one] }
    if (ok || (names in said)) continue
    said[names] = 1; found("missing-dep", target, "includes " here " and gets it from no dependency: deps needs " names)
  }
}
function instead(target, dependency,    at, one, here, count, each, kept, names, said) { # what the target includes and gets through this dependency alone
  split("", offered); offer(target)
  for (at = 1; at <= deps[target]; at++) if (dep_of[target, at] != dependency) offer(dep_of[target, at])
  split("", kept); for (one in offered) kept[one] = 1
  split("", offered); offer(dependency); split("", said); names = ""
  for (at = 1; at <= got[target]; at++) {
    here = gets[target, at]; count = split(owners[here], each, "\n") - 1
    for (one = 1; one <= count; one++) if (each[one] in kept) break
    if (one <= count) continue
    for (one = 1; one <= count; one++) if ((each[one] in offered) && !(each[one] in said)) { said[each[one]] = 1; names = names " " each[one]; break }
  }
  return names == "" ? "" : "; it includes what comes through that one: name" names " instead"
}
function unused(target, dependency, shared) {
  if (asks) { print target "\t" dependency; return }
  if (shared) { idle[package_of(target) "\t" dependency] = target; return }
  found("unused-dep", target, "depends on " dependency ", and no file of it includes a header or names a function of that" instead(target, dependency))
}
function check(target, at,    dependency, list, shared, place) {
  dependency = dep_of[target, at]; list = dep_list[target, at]; place = package_of(target) SUBSEP dependency
  if (!(dependency in type) || !(place in written)) return
  shared = written[place] ~ /shared/
  if (!((target, dependency) in used) && !(target in holes) && !(dependency in holes)) { unused(target, dependency, shared); return }
  if (asks) return
  if (shared) busy[package_of(target) "\t" dependency] = 1
  else if (list == "exported_deps" && type[target] == "cxx_library" && !((target, dependency) in shown) && !(target in holes) && blind[dependency] <= 0)
    found("needless-export", target, "offers " dependency " on, and no public header of it includes it: deps is the place")
}
part == "files" { present[$1] = 1; next }
part == "targets" {
  label = $1
  if (label ~ /:.*__/) next
  if ($2 == "type") { type[label] = $3; names[++targets] = label; next }
  if ($2 == "deps" || $2 == "exported_deps") {
    dep_of[label, ++deps[label]] = $3; dep_list[label, deps[label]] = $2
    if ($2 == "exported_deps") export_of[label, ++exports[label]] = $3
    next
  }
  if ($2 == "built") { # a header that a build writes, by the path that an include names
    built[$3] = 1; blind[label]--; owners[$3] = owners[$3] label "\n"; own_header[label, $3] = 1; next
  }
  if (!($3 in present)) { holes[label] = 1; if ($2 == "header") blind[label]++; next } # written by a build: what it includes is not known here
  file_of[label, ++files[label]] = $3; kind_of[label, files[label]] = $2
  if ($2 == "header") { owners[$3] = owners[$3] label "\n"; own_header[label, $3] = 1 }
  next
}
part == "includes" { include_of[$1, ++includes[$1]] = $2; next }
part == "written" { written[$1, $2] = written[$1, $2] $3; next }
part == "used" { used[$1, $2] = 1; next }
END {
  for (at = 1; at <= targets; at++) for (file = 1; file <= files[names[at]]; file++) {
    path = file_of[names[at], file]
    read_includes(names[at], path, kind_of[names[at], file] == "header" && !inner(path, names[at]))
  }
  for (at = 1; at <= targets; at++) {
    for (one = 1; one <= deps[names[at]]; one++) check(names[at], one)
    if (!asks && type[names[at]] == "cxx_library") missing_exports(names[at])
    if (!asks) missing_deps(names[at])
  }
  if (asks) exit 0
  for (pair in idle) if (!(pair in busy)) {
    split(pair, two, "\t"); found("unused-dep", idle[pair], "and no other target that takes the list uses " two[2] ", which stands in a shared list")
  }
  print "links: " targets " targets, " findings + 0 " findings"
}
