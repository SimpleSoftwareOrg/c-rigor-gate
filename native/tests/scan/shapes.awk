# awk -v seed=N -v types=N -v out=FILE -f shapes.awk: one random C program in FILE.c, and in FILE.want what is true of it, which is known here
# because each type is made to hold a function pointer or not:   LINE cast|union held|data|plain
# (LINE of a conversion of a pointer to an array of the type, or of the first line of a union; plain: data without a shape that may stay unread,
# so that a scanner which reads nothing is not green). FILE.inc is a header that it includes many times.
function number(limit) { state = (state * 69069 + 1) % 4294967296; return int(state / 65536) % limit }
function chance(percent) { return number(100) < percent }
function pick(list, parts) { return parts[1 + number(split(list, parts, "|"))] }
function fresh(prefix) { return prefix (++names) }
function emit(text, parts) { line += split(text, parts, "\n"); print text > (out ".c") }

function letters() { return pick("\331\242|\331\242\331\243|$f|\303\251|$|_\331\243|\303\251\331\242|\316\261\316\262") } # digits, a dollar and letters outside ASCII

function leaf(held, name) {
  name = fresh("m")
  if (held) return pick("callback " name ";|step *" name ";|int (*" name ")(int);|callback const " name "[2];|step **" name ";|constant " name "[1][2];|callbacks " name ";")
  if (chance(25)) return pick("char " name "[sizeof(" stray() ")];|int " name " : 3 + (sizeof(" stray() ") > 0);|_Static_assert(sizeof(" stray() ") > 0, \"\"); int " name \
    ";|enum { E" name " = sizeof(" stray() ") } " name ";|int " name "[sizeof(((" stray() "){0}))];|_Alignas(" stray() ") char " name ";")
  return pick("int " name ";|const char *" name ";|long " name "[3];|unsigned " name " : 3;|enum { E" name " } " name ";|void *" name ";|bytes " name ";|double " name "[2][2];")
}
# an unnamed record that belongs to no member
function stray(kind) {
  kind = pick("struct|union")
  return kind " { " pick("int x;|callback run;|char text[3];|struct { callback run; } in;") " }"
}
function body(held, depth, count, hot, i, text) {
  count = 1 + number(4)
  hot = held ? 1 + number(count) : 0
  for (i = 1; i <= count; i++) text = text " " member(i == hot, depth)
  return text " int " fresh("m") ";"
}
function record(held, depth, text) {
  text = body(held, depth)
  if (chance(15)) return pick("struct|union") " " fresh("inner") (odd && chance(40) ? letters() : "") " {" text " }"
  if (odd && chance(8)) return "_Atomic(struct {" text " })"
  if (odd && chance(8)) return "__typeof__(struct {" text " })"
  if (odd && chance(15) && text !~ /\n/) return "GROUP(" text ")"
  return pick("struct|union") " {" text " }"
}
function declarators(count, text, name) {
  count = number(3)
  while (count-- > 0) text = text pick("*NAME, |*NAME[2], |" (odd ? "(*NAME)[2], |" : "") "NAME, |NAME[2], ")
  text = text pick("NAME|NAME[2]|(NAME)|(NAME)[1][2]")
  while (text ~ /NAME/) sub(/NAME/, fresh("m"), text)
  return text
}
function before() { return pick("||||const |volatile |__extension__ |QUALIFIED |ALIGNED |_Alignas(16) |_Alignas(struct { _Alignas(16) long wide; callback run; }) |_Alignas(struct { _Alignas(16) long wide; }) ") }
# two members of a list macro: the unnamed records of both stand at one place
function listed(held, first) {
  first = held && chance(50)
  return "\n#define LIST(ONE) ONE(" (first ? "callback" : "long") ", " fresh("m") ") ONE(" (held && !first ? "callback" : "int") ", " fresh("m") \
    ")\nLIST(" pick("LINE|FORM|SPACED") ")\n#undef LIST\n"
}
function included(field, ending) {
  return "\n#define FIELD " field "\n" before() "\n#include \"" base ".inc\"\n" ending ";\n#undef FIELD\n"
}
# one header twice in a record: the same file, line and column for a record of data and for another
function twice(held, first) {
  first = held && chance(50)
  if (chance(30)) return "char " fresh("m") "[sizeof(\n#define FIELD " leaf(!held) "\n#include \"" base ".inc\"\n)];\n#undef FIELD\n" included(leaf(held), chance(50) ? declarators() : "")
  return included(leaf(first), chance(50) ? declarators() : "") included(leaf(held && !first), chance(50) ? declarators() : "")
}
function pair(held, first) {
  first = held && chance(50)
  return pick("PAIR|SPLIT") "(" record(first, 0) ", " fresh("m") ", " record(held && !first, 0) ", " fresh("m") ")"
}
function member(held, depth, kind) {
  kind = number(100)
  if (depth == 0 || kind < 25) return leaf(held)
  if (odd && kind < 37) return listed(held)
  if (odd && kind < 49) return twice(held)
  if (odd && kind < 57) return pair(held)
  if (kind < 72) return before() pick("struct|union") " {" body(held, depth - 1) " };"
  if (kind < 80) return record(held && chance(50), 0) " *" fresh("m") "; " before() record(held, depth - 1) " " declarators() ";"
  return before() record(held, depth - 1) pick("|||| const| volatile| QUALIFIED") " " declarators() ";"
}
# a record with a name, each time in another form; a record of the other kind stands beside it under a name like it
function type(name, held, form, text, plain) {
  text = body(held, 1 + number(3))
  form = number(7)
  if (!odd && form == 3) form = 2
  plain = name
  sub(/[^A-Za-z0-9_].*/, "", plain)
  if (plain != name) emit("struct " plain " { int x; }; typedef int " plain ";")
  else if (form > 1 && chance(60)) emit("struct " name " { int x; };")
  if (form == 0) emit("struct " name " {" text " }; typedef struct " name " " name ";")
  else if (form == 1) emit("typedef struct " name " {" text " } " name ";")
  else if (form == 2) emit("typedef struct {" text " } *P" name ", " name ", A" name "[2];")
  else if (form == 3) emit("typedef " pick("const |volatile |QUALIFIED ") "struct {" text " } " name ", *P" name ";")
  else if (form == 4) emit("typedef struct {" text " } (*F" name ")(int), S" name ", " name ";")
  else if (form == 5) emit("typedef struct { struct {" text " } in; } " name ";")
  else emit("typedef struct { char room[sizeof(" stray() ")]; struct {" text " } in[2]; } " name ";")
}
function converted(name, held, use) {
  use = fresh("use")
  emit("typedef " pick("||const ") name " V" name pick("||[2]") "; struct H" name " { " pick("|int first; ") pick("V|") name " in" pick("||[2]") "; };")
  want(held, "cast", "void " use "a(" name " (*held)[3]) { sink((void *)held); }")
  want(held, "cast", "void " use "b(V" name " (*held)[3]) { sink((void *)held); }")
  want(held, "cast", "void " use "c(struct H" name " (*held)[2]) { sink((void *)held); }")
}
function want(held, kind, text) {
  print line + 1, kind, held ? "held" : odd ? "data" : "plain" > (out ".want")
  emit(text)
}
function either(name, held) {
  want(held, "union", "union U" name " { char bytes[4]; " (chance(50) ? name " in;" : member(held, 2)) " long last; };")
}
BEGIN {
  state = seed * 7919 + 17
  for (i = 0; i < 9; i++) number(2)
  base = out
  sub(/.*\//, "", base)
  print "struct { FIELD }" > (out ".inc")
  emit("typedef int step(int); typedef step *callback; typedef const callback constant; typedef callback callbacks[2]; typedef unsigned char bytes[4]; void sink(void *);")
  emit("#define GROUP(...) struct { __VA_ARGS__ }\n#define QUALIFIED const volatile\n#define ALIGNED _Alignas(struct { _Alignas(16) long wide; })")
  emit("#define LINE(kind, name) struct { _Alignas(16) kind name; };\n#define FORM(kind, name) struct { kind name; };\n#define SPACED(kind, name) _Alignas(struct { _Alignas(16) long wide; }) struct { kind name; };")
  emit("#define PAIR(left, one, right, two) left one; right two;\n#define SPLIT(left, one, right, two) const left one; struct { int x; } one##c, *one##p; right two;")
  for (i = 1; i <= types; i++) {
    held = chance(60)
    odd = chance(75)
    name = "T" i "x" (odd && chance(25) ? letters() : "")
    type(name, held)
    converted(name, held)
    either(name, held)
  }
}
