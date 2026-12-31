# The definitions of the event contract that a search of the text finds, for tools/catalogs.sh: awk -f catalog_definitions.awk < PATHS
# Each path of a .c or .h file gives lines KIND<TAB>PATH<TAB>LINE<TAB>NAME<TAB>static or -<TAB>the names in its value:
#   catalog, entry, list (of entries or catalogs), fields    one of the spellings that catalog_scan reads (docs/catalog.md)
#   odd       a definition with a value in any other spelling, in a header, in a function or by a macro, or another name for a type; NAME is its text
# Comments, strings and the lines of the preprocessor are taken out first; both sides of an #if are read. Exit 2: a file that cannot be read,
# or that ends inside of a bracket, a comment, a string or a statement, as after two sides of an #if with a bracket each: what follows is not known.
BEGIN { contract = "ev_(catalog|entry|field)"; edge = "[^A-Za-z0-9_]"; OFS = "\t" }
{
    path = $0; text = ""; seen = 0; held = 0; count = 0
    while ((state = (getline line < path)) > 0) { given[++count] = line; if (line ~ /ev_(catalog|entry|field)/) seen = 1 }
    if (state < 0) refuse("cannot be read")
    close(path)
    if (!seen) next
    commented = 0; directive = 0
    for (at = 1; at <= count; at++) {
        line = plain(given[at])
        if (directive || line ~ /^[ \t]*(#|%:)/) {
            if (!directive) { first = at; whole = "" }
            whole = whole " " line; directive = line ~ /\\[ \t\r]*$/
            if (!directive && whole ~ /define/ && (" " whole " ") ~ (edge contract edge)) print "odd", path, first, squeezed(whole), "-", ""
            line = ""
        }
        text = text line "\n"
    }
    if (commented || directive) refuse("ends inside of a comment or of a line that goes on")
    statements()
}
function refuse(why) { print "catalogs.sh: " path " " why > "/dev/stderr"; exit 2 }
function plain(line,    out, end) { # without comments, a string or character as ""
    out = ""
    while (line != "") {
        if (commented) { end = index(line, "*/"); if (!end) return out; line = substr(line, end + 2); commented = 0; out = out " "; continue }
        if (!match(line, /["'\/]/)) return out line
        out = out substr(line, 1, RSTART - 1); line = substr(line, RSTART)
        if (substr(line, 1, 2) == "//") return out
        if (substr(line, 1, 2) == "/*") { commented = 1; line = substr(line, 3) }
        else if (match(line, /^"([^"\\]|\\.)*"/) || match(line, /^'([^'\\]|\\.)*'/)) { out = out "\"\""; line = substr(line, RLENGTH + 1) }
        else if (line !~ /^\//) refuse("has a string that does not end on its line (" at ")")
        else { out = out "/"; line = substr(line, 2) }
    }
    return out
}
function squeezed(some) { gsub(/[ \t\r\n\f\v]+/, " ", some); sub(/^ /, "", some); sub(/ $/, "", some); return some }
function spaced(some) { gsub(/[*=]/, " & ", some); return squeezed(some) }
function lines_of(some) { return gsub(/\n/, "", some) }
function statements(    depth, sign, piece, outer, inner, in_function, number, begun, value) { # `outer` is the statement with the inside of its brackets left out
    depth = 0; outer = ""; inner = ""; in_function = 0; number = 1; begun = 0
    while (match(text, /[][(){};]/)) {
        piece = substr(text, 1, RSTART - 1); sign = substr(text, RSTART, 1); text = substr(text, RSTART + 1)
        if (!begun && piece ~ /[^ \t\r\n\f\v]/) { match(piece, /[^ \t\r\n\f\v]/); begun = number + lines_of(substr(piece, 1, RSTART - 1)) }
        if (!begun) begun = number + lines_of(piece)
        number += lines_of(piece)
        if (!depth) outer = outer piece; else inner = inner piece
        if (sign == ";" && !depth) { judged(spaced(outer), inner, begun); outer = inner = ""; begun = 0; continue }
        if (sign ~ /[[({]/) {
            if (!depth) { in_function = sign == "{" && squeezed(outer) ~ /\)$/ && outer !~ /=/; outer = outer " " sign; value = inner; inner = "" } else inner = inner sign
            depth++
        } else if (sign == ";") inner = inner sign
        else if (depth && !--depth) {
            if (sign != "}" && inner ~ /[^ \t\n]/) outer = outer "."
            outer = outer sign " "; if (sign != "}") inner = value
            if (sign == "}" && in_function) { local_ones(inner, begun); outer = inner = ""; begun = 0; in_function = 0 }
        } else if (depth) inner = inner sign
        else refuse("closes a bracket that is not open (" number ")")
    }
    if (depth || (outer text) ~ /[^ \t\r\n\f\v]/) refuse("ends inside of the statement that begins on line " (begun ? begun : number))
}
function local_ones(body, begun) {
    if (body ~ (edge contract "([ \t\n]+const)?[ \t\n]+[A-Za-z_][A-Za-z0-9_]*[ \t\n]*([[][^]]*[]][ \t\n]*)?=[ \t\n]*[{]")) print "odd", path, begun, "a definition inside a function", "-", ""
}
function judged(outer, body, begun,    held, kept, name, kind, part) {
    if ((" " outer " ") !~ (edge contract edge)) return
    if (outer ~ /^typedef /) {
        if (outer !~ /^typedef struct ((ev_catalog |ev_entry |ev_field )?[{][}] |ev_catalog |ev_entry |ev_field )(ev_catalog|ev_entry|ev_field)$/) print "odd", path, begun, outer, "-", ""
        return
    }
    if (outer !~ / = / || outer ~ /^(static )?const ev_(catalog|entry|field) [*] (const )?[A-Za-z_][A-Za-z0-9_]* = /) return
    kept = outer ~ /^static / ? "static" : "-"; name = outer; sub(/^static /, "", name)
    if (name ~ /^const ev_(catalog|entry) [A-Za-z_][A-Za-z0-9_]* = [{][}]$/) { split(name, part, " "); kind = part[2] == "ev_entry" ? "entry" : "catalog"; name = part[3] }
    else if (name ~ /^const ev_field [A-Za-z_][A-Za-z0-9_]* \[\] = [{][}]$/) { split(name, part, " "); kind = "fields"; name = part[3] }
    else if (name ~ /^const ev_(catalog|entry) [*] const [A-Za-z_][A-Za-z0-9_]* \[\] = [{][}]$/) { split(name, part, " "); kind = "list"; name = part[5] }
    if (kind == "" || path ~ /\.h$/) { print "odd", path, begun, outer, "-", ""; return }
    gsub(/[^A-Za-z0-9_]+/, " ", body)
    print kind, path, begun, name, kept, squeezed(body)
}
