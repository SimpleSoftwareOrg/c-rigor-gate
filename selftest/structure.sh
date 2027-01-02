#!/usr/bin/env bash
# Self-test of `rigor structure` (T011): the `c_structure` facts on RE, and the recursion and size/complexity
# gate. The throwaway product is selftest/structure_product (copied to a scratch package). Every red case is a
# module of its own, so its finding is the only one; the green module sits at every limit and passes.
# Needs bash, jq, tools/buck2. STRUCTURE_COLD=1 stamps the sources with a fresh nonce so that
# nothing can come from the RE cache (the cold action count of the report).
set -uo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$root"
B=(tools/buck2)
scratch="selftest/scratch_st"
pkg="//selftest/scratch_st"
out="$(mktemp -d)"
cleanup() { rm -rf "$scratch" "$out"; }
trap cleanup EXIT
RIGOR=(gate/rigor)

step=0
fail() { echo "FAIL [$step]: $1" >&2; [ -n "${2:-}" ] && { echo "---- output ----" >&2; tail -n 40 "$2" >&2; }; exit 1; }
begin() { step=$((step + 1)); echo "[$step] $1"; CUR="$1"; }
strip_ansi() { sed 's/\x1b\[[0-9;]*m//g'; }
run() { local log="$1"; shift; "${B[@]}" "$@" 2>&1 | strip_ansi > "$log"; return "${PIPESTATUS[0]}"; }
# executed <log>: remote + local commands buck2 reports (cache hits are not counted)
executed() { awk '/Commands:/ { for (i = 1; i <= NF; i++) { if ($i == "remote:") r = $(i+1); if ($i == "local:") l = $(i+1) } gsub(/[^0-9]/, "", r); gsub(/[^0-9]/, "", l); print r + l; found = 1 } END { if (!found) print 0 }' "$1" | tail -1; }

rm -rf "$scratch"
cp -r selftest/structure_product "$scratch"
if [ -n "${STRUCTURE_COLD:-}" ]; then
  nonce="$(cat /proc/sys/kernel/random/uuid)-$$"
  for f in "$scratch"/*.c; do sed -i "\$ s|\$| /* nonce $nonce */|" "$f"; done
fi

GREEN="clean"
RED="selfrec mutual macrorec cleanuprec asmrec aliasrec len21 params5 nest4 fpcycle boolcycle callbackcycle gotos linehide packed longline macrofn file501 splitbody castcycle voidcastcycle tpcallback threadvalue threadalias threadhop threadring threadkey threadagain gridcycle gridheld sizedheld aliasheld listheld unionheld"
TYPED="ports tpgreen threadnamed gridports"
OTHER="xa xb ptrcast ptrcast_ok narrowcast narrowenum narrowmask narrowok narrowconv narrowmaskok unionbad unionloose uniontag sidemulti sidecond sideok namebad namefuture namecoll nameok intbad intok charbad charok resultok resultvoid resultloose returnok returnbad keptglobal keptrelay keptresult keptok keptout keptopen"
# Modules whose real build is refused before any fact exists.
IMPOSSIBLE="included stmtexprrec stmtnest unprotocycle narrowrename resultdrop"

targets() { local n; for n in "$@"; do printf '%s ' "$pkg:${n}_s"; done; }

build_all() {
  local log="$1" name path
  # shellcheck disable=SC2046
  run "$log" build $(targets $GREEN $TYPED $RED $OTHER) --show-full-output || return 1
  rm -rf "$out/facts"; mkdir -p "$out/facts"
  for name in $GREEN $TYPED $RED $OTHER; do
    path="$(awk -v t="$pkg:${name}_s" 'index($1, t) {print $2}' "$log" | tail -1)"
    [ -f "$path" ] || { echo "no facts for $name: '$path'" >&2; return 1; }
    cp "$path" "$out/facts/$name.json"
  done
}
# The callbacks each module declares (#263): the parameters and ports its calls through a function pointer read
declare -A CALLBACKS=([fpcycle]='"run:fn"' [boolcycle]='"can_run:check"' [castcycle]='"run:fn"' [gridcycle]='"run:fn"'
  [gridports]='"grid_ops.read", "grid_write:fn"' [gridheld]='"grid_ops.read", "grid_write:fn"'
  [sizedheld]='"view.run"' [aliasheld]='"view.run"' [listheld]='"port.run"' [unionheld]='"port.run"'
  [ports]='"fs_ops.read", "sys_write:fn"' [clean]='"apply:fn"')
# The functions whose result each module may drop with a cast to void (#76); set by a case
declare -A DISCARDABLE=()
# gate <name>... : run `rigor structure` on the facts of the named modules (one table for all of them, #31)
gate() {
  rm -rf "$out/case"; mkdir -p "$out/case"
  : > "$out/policy.toml"
  # CAST_MODULE=<name>: the one module the policy lets cast pointers (T040); the cases about other rules need it
  # where their source casts a pointer, so that each of them still gives exactly its own finding
  [ -n "${CAST_MODULE:-}" ] && printf '[global]\ncast_module = "%s:%s"\n' "$pkg" "$CAST_MODULE" >> "$out/policy.toml"
  # ALLOW_UNIONS=<name>: the one module the policy lists under allow_unions (T041)
  [ -n "${ALLOW_UNIONS:-}" ] && printf '[global]\nallow_unions = ["%s:%s"]\n' "$pkg" "$ALLOW_UNIONS" >> "$out/policy.toml"
  # STATUS_TYPE=<type>: the status type of the product (#77)
  [ -n "${STATUS_TYPE:-}" ] && printf '[global]\nstatus_type = "%s"\n' "$STATUS_TYPE" >> "$out/policy.toml"
  local n
  for n in "$@"; do
    cp "$out/facts/$n.json" "$out/case/$n.json"
    printf '[module."%s:%s"]\n' "$pkg" "$n" >> "$out/policy.toml"
    [ -z "${CALLBACKS[$n]:-}" ] || printf 'callbacks = [%s]\n' "${CALLBACKS[$n]}" >> "$out/policy.toml"
    [ -z "${DISCARDABLE[$n]:-}" ] || printf 'discardable = [%s]\n' "${DISCARDABLE[$n]}" >> "$out/policy.toml"
  done
  "${RIGOR[@]}" structure --facts "$out/case" --policy "$out/policy.toml" --out "$out/result.json" > "$out/gate.log" 2>&1
  GATE_CODE=$?
}
tool() { bash selftest/tool.sh "$@"; }
json() { tool say "$1" "$out/result.json"; }
rules() { json '[.findings | list[].rule] | unique'; }
nfind() { json '.findings | list | length'; }

# --------------------------------------------------------------------------------------
begin "build the structure facts of 56 modules on RE (cold if STRUCTURE_COLD=1)"
build_all "$out/build1.log" || fail "$CUR: buck2 build failed" "$out/build1.log"
COLD="$(executed "$out/build1.log")"
echo "    executed $COLD actions"

begin "GREEN: the module that sits at every limit passes with no finding"
gate clean
[ "$GATE_CODE" = 0 ] || fail "$CUR: expected exit 0, got $GATE_CODE" "$out/gate.log"
[ "$(nfind)" = 0 ] || fail "$CUR: findings on the clean module" "$out/gate.log"
tool holds 'functions | .exact20.body_lines == 20 and .four_params.params == 4 and .nest3.nesting == 3 and .decisions10.cyclomatic == 10
  and .decisions10.statements == 20 and .statements20.statements == 20 and (.apply.indirect | length) > 0 and (.twice | need("indirect") | length) == 0
  and (.use_apply.refs | length) > 0' "$out/facts/clean.json" || fail "$CUR: the clean module is not at its limits"
echo "    exact20 = 20 lines, four_params = 4, nest3 = 3, decisions10 = 10 decisions and 20 statements, apply() has an indirect call site, twice() is address-taken"
echo "    $(json '.metadata.indirect_sites') / address taken: $(json '.metadata.address_taken')"

check_red() { # name rule value-or-empty
  local name="$1" rule="$2" value="${3:-}"
  gate "$name"
  [ "$GATE_CODE" = 1 ] || fail "$CUR: $name passed (exit $GATE_CODE)" "$out/gate.log"
  [ "$(rules)" = "[\"$rule\"]" ] || fail "$CUR: $name gave $(rules), expected only $rule" "$out/gate.log"
  [ "$(nfind)" = 1 ] || fail "$CUR: $name gave $(nfind) findings" "$out/gate.log"
  if [ -n "$value" ]; then
    [ "$(json '.findings[0].value')" = "$value" ] || fail "$CUR: $name measured $(json '.findings[0].value'), expected $value"
    echo "    $name -> $rule: measured $value, limit $(json '.findings[0].limit')"
  else
    echo "    $name -> $rule"
  fi
}

begin "RED (B1): recursion is found, alone, however it is spelled"
check_red selfrec recursion
check_red mutual recursion
gate mutual
[ "$(json '[.findings[0].cycle[] | split(" (")[1] | split(":")[0]] | unique')" = '["selftest/scratch_st/ping.c","selftest/scratch_st/pong.c"]' ] \
  || fail "$CUR: the cycle does not name both files"
echo "    mutual: cycle across two files: $(json '.findings[0].cycle')"
check_red macrorec recursion
check_red cleanuprec recursion
gate asmrec
[ "$GATE_CODE" = 1 ] && [ "$(rules)" = '["declaration-type-mismatch","recursion"]' ] && [ "$(nfind)" = 2 ] ||
  fail "$CUR: asmrec gave $(rules)" "$out/gate.log"
tool holds '[.findings[] | select(.rule == "declaration-type-mismatch") | [.name, .why]] == [["hop", "undefined"]]' "$out/result.json" ||
  fail "$CUR: the asm-labelled declaration of asmrec is not undefined"
echo "    asmrec -> recursion, and hop (another name of loop_fn only at link time) -> declaration-type-mismatch (undefined)"
check_red aliasrec recursion

begin "RED (B1): a cycle across two modules"
gate xa xb
[ "$GATE_CODE" = 1 ] && [ "$(rules)" = '["recursion"]' ] && [ "$(nfind)" = 1 ] || fail "$CUR: expected one recursion finding" "$out/gate.log"
echo "    $(json '.findings[0].cycle')"
gate xa
[ "$GATE_CODE" = 1 ] && [ "$(rules)" = '["declaration-type-mismatch"]' ] && [ "$(json '.findings[0].why')" = undefined ] ||
  fail "$CUR: xa alone has no cycle, and its callee is undefined: $(rules)" "$out/gate.log"
echo "    xa alone: no cycle (a callee the product does not define is a leaf), the callee's declaration is undefined"

begin "RED (B1): indirect calls: a pointer cycle, and a callback handed to code outside the product"
check_red fpcycle indirect-cycle-possible
check_red boolcycle indirect-cycle-possible
CAST_MODULE=callbackcycle check_red callbackcycle indirect-cycle-possible
echo "    callbackcycle sites: $(json '.findings[0].sites')"

begin "T063: calls through a value are resolved by function type; a conversion of a function pointer unties the types"
gate ports
[ "$GATE_CODE" = 0 ] && [ "$(nfind)" = 0 ] || fail "$CUR: two ops tables of different types must pass (the untyped rule found a cycle here)" "$out/gate.log"
echo "    ports: lazy_read (int(int)) reaches sys_write, which calls through long(long,long): no cycle, no finding"
# castcycle and voidcastcycle: exactly one error, the cycle, plus the info that says why the types were not trusted
check_typed_red() {
  local name="$1" errors="${2:-[\"indirect-cycle-possible\"]}" count="${3:-1}"
  gate "$name"
  [ "$GATE_CODE" = 1 ] || fail "$CUR: $name passed (exit $GATE_CODE)" "$out/gate.log"
  [ "$(json '[.findings[] | select(need("severity") == "error").rule] | unique')" = "$errors" ] \
    || fail "$CUR: $name gave $(rules), expected the cycle" "$out/gate.log"
  [ "$(json '[.findings[] | select(need("severity") == "error")] | length')" = "$count" ] || fail "$CUR: $name gave other errors" "$out/gate.log"
  [ "$(json '[.findings[] | select(need("severity") == "info").rule] | unique')" = '["indirect-untyped-fallback"]' ] \
    || fail "$CUR: $name: the untyped fallback must be reported as info" "$out/gate.log"
  echo "    $name -> indirect-cycle-possible via $(json '.findings[0].path'); fallback: $(json '[.findings[] | select(need("rule") == "indirect-untyped-fallback").reason]')"
}
CAST_MODULE=castcycle check_typed_red castcycle
# voidcastcycle also calls through a cast of a void pointer, which no callback declaration can cover (#263)
CAST_MODULE=voidcastcycle check_typed_red voidcastcycle '["fnptr-not-constant","indirect-cycle-possible"]' 2
tool holds 'functions | .run.indirect[0].type == "int ( int )" and .hidden.type == "long ( long )" and (.hidden.conversions | length) > 0' "$out/facts/castcycle.json" ||
  fail "$CUR: the cast facts are missing"
echo "    castcycle facts: run() calls int(int), hidden() is long(long) and is cast to it"

begin "a pointer to an array of plain data is no function pointer: the call types stay trusted beside it, a true cycle stays found, and an array of function pointers still unties them"
gate gridports
[ "$GATE_CODE" = 0 ] && [ "$(nfind)" = 0 ] || fail "$CUR: a cleared grid of integers untied the types of gridports" "$out/gate.log"
check_red gridcycle indirect-cycle-possible
check_typed_red gridheld
tool holds '[functions | .[] | .conversions // [] | .[]] == []' "$out/facts/gridcycle.json" || fail "$CUR: gridcycle records a conversion"
echo "    gridports: no finding; gridcycle: the cycle, alone, and no untyped call; gridheld: the cycle that only untied types give"

begin "a function pointer in an unnamed record unties the call types, also behind an unnamed record of sizeof and under the second name of a typedef: the cycle through it is found"
check_typed_red sizedheld
check_typed_red aliasheld

begin "two unnamed members of one macro stand at one place, so neither is tied to its record: the type stays unread and the cycle is found, through an array and through a union"
check_typed_red listheld
ALLOW_UNIONS=unionheld check_typed_red unionheld

begin "T106: a callback handed to a gate-owned vendored library can only call into that library through what it was handed"
gate tpgreen
[ "$GATE_CODE" = 0 ] && [ "$(nfind)" = 0 ] || fail "$CUR: tpgreen (mbedTLS shape: registered callbacks that do not call the library, registrar behind an ops table) must pass" "$out/gate.log"
echo "    tpgreen: no finding; library callbacks $(json '.metadata.library_callbacks')"
CAST_MODULE=tpcallback check_red tpcallback indirect-cycle-possible
[ "$(json '.findings[0].sites')" = '["selftest/scratch_st/tpcallback.c:8 callback:mbedtls_ssl_write (library mbedtls)"]' ] \
  || fail "$CUR: tpcallback site is $(json '.findings[0].sites')" "$out/gate.log"
echo "    tpcallback sites: $(json '.findings[0].sites')"

begin "a thread runs the function that pthread_create names, as if it was called there; what is given as a value may be any function"
gate threadnamed
[ "$GATE_CODE" = 0 ] && [ "$(nfind)" = 0 ] || fail "$CUR: threadnamed (a start function in an ops table that names what the thread runs) must pass" "$out/gate.log"
echo "    threadnamed: no finding"
check_red threadvalue indirect-cycle-possible
check_red threadalias indirect-cycle-possible
check_red threadhop indirect-cycle-possible
[ "$(json '.findings[0].path | length')" = 2 ] || fail "$CUR: threadhop goes $(json '.findings[0].path')" "$out/gate.log"
echo "    threadhop: $(json '.findings[0].path') and back by $(json '.findings[0].sites')"
check_red threadring indirect-cycle-possible
[ "$(json '[.findings[] | .path, .through | length]')" = '[3,1]' ] || fail "$CUR: threadring goes $(json '[.findings[] | [.path, .through]]')" "$out/gate.log"
echo "    threadring: $(json '.findings[0].path') through $(json '.findings[0].through') and back by $(json '.findings[0].sites')"
check_red threadkey indirect-cycle-possible
[ "$(json '[.findings[] | select(.function == "start") | .path, .through | length]')" = '[2,1]' ] || fail "$CUR: threadkey goes $(json '[.findings[] | [.path, .through]]')" "$out/gate.log"
echo "    threadkey: $(json '.findings[] | select(.function == "start") | [.path, .through]')"
check_red threadagain recursion

begin "T040: pointer casts are red outside the one declared module, green inside it; implicit void * and casts to void * or bytes pass"
check_red ptrcast pointer-cast
[ "$(json '.findings[0].cast')" = "byte-to-object" ] || fail "$CUR: ptrcast is $(json '.findings[0].cast'), expected byte-to-object" "$out/gate.log"
echo "    ptrcast -> pointer-cast byte-to-object: $(json '.findings[0].source') -> $(json '.findings[0].target')"
CAST_MODULE=ptrcast gate ptrcast
[ "$GATE_CODE" = 0 ] && [ "$(nfind)" = 0 ] || fail "$CUR: the cast module may cast" "$out/gate.log"
gate ptrcast_ok
[ "$GATE_CODE" = 0 ] && [ "$(nfind)" = 0 ] || fail "$CUR: ptrcast_ok (implicit void *, casts to void * and char *) must pass" "$out/gate.log"
CAST_MODULE=ptrcast gate ptrcast ptrcast_ok
[ "$GATE_CODE" = 0 ] || fail "$CUR: the cast module may cast next to another module" "$out/gate.log"
tool holds '(.[0] | [.units | list[].functions | list[].pointer_casts] | . != [] and all(. == []))
  and ([.[1].units[].functions[].pointer_casts[].kind] | sort) == ["integer-to-pointer", "pointer-to-integer"]' "$out/facts/ptrcast_ok.json" "$out/facts/castcycle.json" ||
  fail "$CUR: the pointer cast facts are not as documented"
echo "    ptrcast_ok records no cast; castcycle records pointer-to-integer and integer-to-pointer"

begin "T069: a narrowing or int-to-enum cast in product text is red; the gate's checked helper (rt/conv.h) and a fitting constant pass"
check_red narrowcast unchecked-narrowing-cast
[ "$(json '.findings[0].cast')" = "narrowing" ] || fail "$CUR: narrowcast is $(json '.findings[0].cast'), expected narrowing" "$out/gate.log"
check_red narrowenum unchecked-narrowing-cast
[ "$(json '.findings[0].cast')" = "to-enum" ] || fail "$CUR: narrowenum is $(json '.findings[0].cast'), expected to-enum" "$out/gate.log"
gate narrowok
[ "$GATE_CODE" = 0 ] && [ "$(nfind)" = 0 ] || fail "$CUR: narrowok (fitting constant, widening casts) must pass" "$out/gate.log"
gate narrowconv
[ "$GATE_CODE" = 0 ] && [ "$(nfind)" = 0 ] || fail "$CUR: narrowconv (conv_size_to_u16 of gate//rt:conv) must pass" "$out/gate.log"
tool holds 'functions | (.conv_size_to_u16.file | endswith("rt/conv.h")) and all(.[]; .int_casts == [])' "$out/facts/narrowconv.json" ||
  fail "$CUR: the facts of narrowconv are not what the rule needs"
echo "    narrowconv reads rt/conv.h from the gate's tree: its helpers are reported, their casts are the gate's"
echo "    narrowcast -> narrowing, narrowenum -> to-enum; narrowok and narrowconv pass"
gate narrowmask
masks="$(grep -c '^[a-z].* mask_.*)$' selftest/structure_product/narrowmask.c)"
[ "$GATE_CODE" = 1 ] && [ "$(rules)" = '["unchecked-narrowing-cast"]' ] && [ "$(json '[.findings[].cast] | unique')" = '["masked"]' ] && [ "$(nfind)" = "$masks" ] ||
  fail "$CUR: narrowmask gave $(nfind) findings of $(rules), expected one masked finding in each of its $masks functions" "$out/gate.log"
gate narrowmaskok
[ "$GATE_CODE" = 0 ] && [ "$(nfind)" = 0 ] || fail "$CUR: narrowmaskok (checked masks, bit work, conv_low_u16) must pass" "$out/gate.log"
echo "    narrowmask -> masked in each of its $masks functions; narrowmaskok passes"

begin "T041: a union is red in a module the policy does not list, and only a tagged union is green in a listed one"
check_red unionbad union-not-allowed
check_red uniontag union-not-allowed
ALLOW_UNIONS=unionloose gate unionloose
[ "$GATE_CODE" != 0 ] && [ "$(rules)" = '["untagged-union"]' ] || fail "$CUR: a bare union in a listed module must be untagged-union, got $(rules)" "$out/gate.log"
ALLOW_UNIONS=uniontag gate uniontag
[ "$GATE_CODE" = 0 ] && [ "$(nfind)" = 0 ] || fail "$CUR: uniontag (enum tag, then the union) must pass in a listed module" "$out/gate.log"
echo "    unionbad, uniontag unlisted -> union-not-allowed; unionloose listed -> untagged-union; uniontag listed -> pass"

begin "T043: more than one side effect per full expression, or one in a condition, is red; one per statement is green"
check_red sidemulti multiple-side-effects
check_red sidecond side-effect-in-condition
gate sideok
[ "$GATE_CODE" = 0 ] && [ "$(nfind)" = 0 ] || fail "$CUR: sideok (one side effect per statement, a for third clause, declarators) must pass" "$out/gate.log"
tool holds '(.[0] | [.units | list[].functions | list[].side_effects] | . != [] and all(. == [])) and [.[1].units[].functions[].side_effects[].kind] == ["multiple"]' \
  "$out/facts/sideok.json" "$out/facts/sidemulti.json" || fail "$CUR: the side effect facts are not as documented"
echo "    sideok records none; sidemulti records one multiple"
echo "    sidemulti -> multiple-side-effects; sidecond -> side-effect-in-condition; sideok -> pass"

begin "#76: a header function without warn_unused_result and a result dropped by a cast to void are red; a status that is read, and a callee the policy names, pass"
check_red resultloose missing-warn-unused-result
check_red resultvoid discarded-result
[ "$(json '.findings[0].name')" = "kv_put" ] || fail "$CUR: resultvoid names $(json '.findings[0].name'), expected kv_put" "$out/gate.log"
DISCARDABLE[resultvoid]='"kv_put"'
gate resultvoid
[ "$GATE_CODE" = 0 ] && [ "$(nfind)" = 0 ] || fail "$CUR: resultvoid with kv_put discardable must pass" "$out/gate.log"
gate resultok
[ "$GATE_CODE" = 0 ] && [ "$(nfind)" = 0 ] || fail "$CUR: resultok (the status is read) must pass" "$out/gate.log"
echo "    resultvoid passes once its policy names kv_put; resultok passes"

begin "#857: the address of an automatic object handed to a function that keeps it is red, through one more function, a result and the caller's own object too; reads, static objects and a list with its nodes in one frame pass"
check_red keptglobal kept-stack-address
check_red keptrelay kept-stack-address
[ "$(json '.findings[0] | "\(.function) \(.name) \(.callee) \(.path | length)"')" = "kept_relayed local hold_relay 3" ] \
  || fail "$CUR: keptrelay must name the local, hold_relay and the three steps to the store" "$out/gate.log"
check_red keptresult returned-stack-address
check_red keptout kept-stack-address
gate keptok
[ "$GATE_CODE" = 0 ] && [ "$(nfind)" = 0 ] || fail "$CUR: keptok (nothing outlives its object) must pass" "$out/gate.log"
gate keptopen
[ "$GATE_CODE" = 0 ] && [ "$(rules)" = '["undecided-stack-address"]' ] && [ "$(json '.findings[0].callee')" = strtol ] \
  || fail "$CUR: keptopen must pass and name strtol as undecided" "$out/gate.log"
echo "    keptok passes; keptopen passes and says that strtol is undecided"

begin "#77: with a status type in the policy, a bool that says whether it worked, a status that is not the first member and a returned -1 are red; without one the gate says how many it did not judge"
STATUS_TYPE="enum ret_status" gate returnbad
[ "$GATE_CODE" = 1 ] && [ "$(rules)" = '["return-convention"]' ] && [ "$(json '[.findings[] | [.name, .why]] | sort')" = \
  '[["ret_count","status-not-first"],["ret_put","bool-without-predicate-name"],["ret_take","returns-negative"]]' ] || fail "$CUR: returnbad gave $(json '[.findings[] | [.rule, .name, .why]]')" "$out/gate.log"
STATUS_TYPE="enum ret_status" gate returnok
[ "$GATE_CODE" = 0 ] && [ "$(nfind)" = 0 ] || fail "$CUR: returnok (a status, a struct with the status first, a value, a predicate) must pass" "$out/gate.log"
gate returnbad
[ "$GATE_CODE" = 0 ] && [ "$(json '[.findings[] | [.rule, .severity, .functions]]')" = '[["no-status-type","info",2]]' ] ||
  fail "$CUR: without a status type, returnbad gave $(json '.findings')" "$out/gate.log"
gate returnok
[ "$GATE_CODE" = 0 ] && [ "$(nfind)" = 0 ] || fail "$CUR: returnok without a status type must pass" "$out/gate.log"
echo "    returnbad -> three return-convention findings, or no-status-type (info) for two functions; returnok -> pass"

begin "T044: reserved names and external names that collide are red; ordinary names, even with underscores inside, are green"
check_red namebad reserved-identifier
check_red namefuture reserved-identifier
gate namecoll
[ "$GATE_CODE" = 1 ] && [ "$(rules)" = '["identifier-collision"]' ] && [ "$(nfind)" = 2 ] || fail "$CUR: namecoll must give two identifier-collision findings, got $(rules) x $(nfind)" "$out/gate.log"
gate nameok
[ "$GATE_CODE" = 0 ] && [ "$(nfind)" = 0 ] || fail "$CUR: nameok (underscore-lowercase locals and members, names that differ in more than case) must pass" "$out/gate.log"
tool holds 'map(.shared.names as $names | [.units | list[].names | list[] | $names[number]]) | (.[0] | all((.defined | type) == "boolean")) and (map(map([need("name", "kind", "scope", "linkage")] | join(" ")))
  | (["_first member member none", "_w object block none", "name_twice function file internal", "name_sum_tags function file external"] - .[0]) == []
    and (.[1] | index("_Count object file internal")) != null)' "$out/facts/nameok.json" "$out/facts/namebad.json" || fail "$CUR: the declared name facts are not as documented"
echo "    nameok and namebad record their names with scope and linkage"
echo "    namebad, namefuture -> reserved-identifier; namecoll -> identifier-collision (both names); nameok -> pass"

begin "T047: plain int, long, short and unsigned in members, file-scope objects and exported signatures are red; fixed-width types are green"
gate intbad
[ "$GATE_CODE" = 1 ] && [ "$(rules)" = '["plain-integer-type"]' ] && [ "$(nfind)" = 4 ] || fail "$CUR: intbad must give four plain-integer-type findings (the member, the object, the short parameter in the prototype and in the definition), got $(rules) x $(nfind)" "$out/gate.log"
gate intok
[ "$GATE_CODE" = 0 ] && [ "$(nfind)" = 0 ] || fail "$CUR: intok (fixed-width types, size_t, bool, char, enum, pointers; plain int only in a local) must pass" "$out/gate.log"
echo "    intbad -> plain-integer-type (long member, unsigned object, short parameter twice); intok -> pass"
begin "T048: plain char as an operand of arithmetic, comparison, shift or index, or widened, is red; bytes as unsigned char are green"
check_red charbad plain-char-arithmetic
gate charok
[ "$GATE_CODE" = 0 ] && [ "$(nfind)" = 0 ] || fail "$CUR: charok (unsigned bytes, char equality with ASCII, char as a call argument) must pass" "$out/gate.log"
tool holds '(.[0] | [.units | list[].functions | list[].plain_chars] | . != [] and all(. == [])) and [.[1].units[].functions[].plain_chars[].context] == ["comparison"]' \
  "$out/facts/charok.json" "$out/facts/charbad.json" || fail "$CUR: the plain char facts are not as documented"
echo "    charok records none; charbad records one comparison"
echo "    charbad -> plain-char-arithmetic; charok -> pass"

begin "RED (B2): the limits of the one table (#31), one case each, the boundary exact (20 passes in the green module, 21 fails)"
check_red len21 function-length 21
check_red linehide function-length 21
check_red file501 file-length 501
check_red params5 parameter-count 5
check_red nest4 nesting-depth 4
check_red gotos cyclomatic-complexity 11
check_red packed statement-count 21
check_red longline line-length 253
check_red macrofn macro-defined-function
check_red splitbody split-function-body

begin "one table (#31): no module is exempt from a limit or gets a cycle as info"
gate len21 file501 params5
[ "$GATE_CODE" = 1 ] && [ "$(rules)" = '["file-length","function-length","parameter-count"]' ] || fail "$CUR: every module is held to the limits" "$out/gate.log"
gate fpcycle
[ "$GATE_CODE" = 1 ] && [ "$(json '.findings[0].severity')" = error ] || fail "$CUR: a possible pointer cycle is an error" "$out/gate.log"
gate clean
[ "$GATE_CODE" = 0 ] && [ "$(json '.metadata.limits.function_lines')" = 20 ] || fail "$CUR: the result names the one table" "$out/gate.log"
echo "    ok (limits $(json '.metadata.limits'))"

begin "fail closed: a module without facts, facts without a module, a dependency without facts, a partial file"
cp "$out/facts/clean.json" "$out/case/clean.json"
printf '[module."%s:clean"]\ncallbacks = ["apply:fn"]\n[module."%s:ghost"]\n' "$pkg" "$pkg" > "$out/policy.toml"
"${RIGOR[@]}" structure --facts "$out/case" --policy "$out/policy.toml" --out "$out/result.json" > "$out/gate.log" 2>&1
[ $? = 1 ] && [ "$(rules)" = '["policy-module-without-facts"]' ] || fail "$CUR: a policy module without facts must fail" "$out/gate.log"
# clean has no table here, so it declares no callback: its call through the parameter of apply() is reported too (#263)
printf '[module."%s:other"]\n' "$pkg" > "$out/policy.toml"
"${RIGOR[@]}" structure --facts "$out/case" --policy "$out/policy.toml" --out "$out/result.json" > "$out/gate.log" 2>&1
[ $? = 1 ] && [ "$(rules)" = '["fnptr-not-constant","module-not-in-policy","policy-module-without-facts"]' ] || fail "$CUR: facts without a policy module must fail" "$out/gate.log"
gate xb
[ "$GATE_CODE" = 1 ] && [ "$(rules)" = '["missing-dep-facts"]' ] || fail "$CUR: xb without the facts of its dependency xa must fail" "$out/gate.log"
tool holds '.units | list | length > 0' "$out/facts/selfrec.json" && jq -c '.units = []' "$out/facts/selfrec.json" > "$out/case/partial.json" || fail "$CUR: cannot make a partial file"
rm -f "$out/case/clean.json"
printf '[module."%s:selfrec"]\n' "$pkg" > "$out/policy.toml"
"${RIGOR[@]}" structure --facts "$out/case" --policy "$out/policy.toml" --out "$out/result.json" > "$out/gate.log" 2>&1
[ $? = 2 ] || fail "$CUR: a facts file whose source has no unit must be exit 2" "$out/gate.log"
[ ! -e "$out/result.json" ] || [ "$(json '.status')" = FAIL ] || fail "$CUR: a stale result reads as PASS"
echo "    ok: findings for the first three, exit 2 for the partial file"

begin "IMPOSSIBLE: what the real build refuses never reaches the gate (#include of a .c, statement expressions, a macro renaming a type of rt/conv.h)"
run "$out/inc.log" build "$pkg:included_s" && fail "$CUR: a source that includes another .c built" "$out/inc.log"
grep -q "'inc2.c' file not found" "$out/inc.log" || fail "$CUR: expected 'file not found'" "$out/inc.log"
echo "    included: 'inc2.c' file not found (only the source being compiled and declared headers are inputs)"
run "$out/unproto.log" build "$pkg:unprotocycle_s" && fail "$CUR: a call through an unprototyped pointer built" "$out/unproto.log"
grep -q "Wstrict-prototypes" "$out/unproto.log" || fail "$CUR: expected -Wstrict-prototypes for unprotocycle" "$out/unproto.log"
echo "    unprotocycle: refused by -Werror (-Wstrict-prototypes)"
for n in stmtexprrec stmtnest; do
  run "$out/$n.log" build "$pkg:${n}_s" && fail "$CUR: $n built" "$out/$n.log"
  grep -q "Wgnu-statement-expression" "$out/$n.log" || fail "$CUR: expected -Wgnu-statement-expression for $n" "$out/$n.log"
  echo "    $n: refused by -Wpedantic -Werror (-Wgnu-statement-expression)"
done
run "$out/rename.log" build "$pkg:narrowrename_s" && fail "$CUR: a product macro renaming a type of rt/conv.h built" "$out/rename.log"
grep -q "rt/conv.h: a macro renames a name the checked conversions use" "$out/rename.log" \
  || fail "$CUR: expected rt/conv.h's #error for narrowrename" "$out/rename.log"
echo "    narrowrename: refused by rt/conv.h (#error: a product macro renames a type its helpers use, T069)"
run "$out/drop.log" build "$pkg:resultdrop_s" && fail "$CUR: an ignored result of kv_put built" "$out/drop.log"
grep -q "Wunused-result" "$out/drop.log" || fail "$CUR: expected -Wunused-result for resultdrop" "$out/drop.log"
echo "    resultdrop: refused by -Werror (-Wunused-result)"

begin "a wrapper unit (a source that only includes its implementation header) is scanned through the real rule"
run "$out/wrap.log" build "$pkg/wrapper:wrap_s" --show-full-output || fail "$CUR: buck2 build failed" "$out/wrap.log"
wpath="$(awk -v t="$pkg/wrapper:wrap_s" 'index($1, t) {print $2}' "$out/wrap.log" | tail -1)"
[ -f "$wpath" ] || fail "$CUR: no facts for the wrapper: '$wpath'" "$out/wrap.log"
tool holds '.units[0] | (.src | endswith("wrapper/wrap.c")) and (.functions | INDEX(.name) | keys == ["wrap_sum", "wrap_twice"] and all(.[]; .file | endswith("wrapimpl.h")))
  and any(.files[]; .lines == 2 and (.path | endswith("wrap.c")))' "$wpath" || fail "$CUR: the wrapper's functions are not reported under the header"
echo "    wrap.c (2 lines) is listed; wrap_sum and wrap_twice are reported under wrapimpl.h"

begin "a generated library's definitions are facts: its header agrees with them, a product's own extern of another type does not"
lpkg="$pkg/linked"
run "$out/linked.log" build "$lpkg:blob_structure" "$lpkg:mode_structure" "$lpkg:user_structure" "$lpkg:hand_structure" --show-full-output ||
  fail "$CUR: buck2 build failed" "$out/linked.log"
for name in blob mode user hand; do
  path="$(awk -v t="$lpkg:${name}_structure" 'index($1, t) {print $2}' "$out/linked.log" | tail -1)"
  [ -f "$path" ] || fail "$CUR: no facts for $name: '$path'" "$out/linked.log"
  cp "$path" "$out/facts/linked_$name.json"
done
tool holds '.shared.linked as $linked | .units | length == 1 and .[0].generated == true and (.[0].functions | length) == 0 and (.[0].files | length) == 0
  and ([.[0].linked[] | $linked[number] | select(.defined) | [.name, .type]] == [["linked_blob", "const unsigned char [37]"], ["linked_blob_len", "const unsigned long"]])' \
  "$out/facts/linked_blob.json" || fail "$CUR: the generated unit of the c_embed does not hold only its definitions"
run "$out/gen.log" build "$lpkg:blob__gen[c]" --show-full-output || fail "$CUR: the generated source of the c_embed did not build" "$out/gen.log"
gen="$(awk -v t="$lpkg:blob__gen[c]" 'index($1, t) {print $2}' "$out/gen.log" | tail -1)"
[ -f "$gen" ] || fail "$CUR: no generated source: '$gen'" "$out/gen.log"
# branch <1|0>: the generated source as the scan (RIGOR_SCAN_TYPES defined) or the build sees it, the definitions only
branch() {
  awk -v scan="$1" '/^#ifdef RIGOR_SCAN_TYPES$/ { inside = 1; keep = scan; next } inside && /^#else$/ { keep = !scan; next }
    inside && /^#endif$/ { inside = 0; next } !inside || keep' "$gen" | grep '^const '
}
[ "$(branch 1)" = "$(branch 0)" ] && [ "$(branch 0)" = $'const unsigned char linked_blob[37] = {\nconst size_t linked_blob_len = 37;' ] ||
  fail "$CUR: the scan and the build do not define the same: '$(branch 1)' / '$(branch 0)'"
echo "    the scan and the build of blob.c define the same: $(branch 0 | head -1) and linked_blob_len"
linked_gate() {
  rm -rf "$out/case"; mkdir -p "$out/case"
  : > "$out/policy.toml"
  local n
  for n in "$@"; do
    cp "$out/facts/linked_$n.json" "$out/case/$n.json"
    printf '[module."%s:%s"]\n' "$lpkg" "$n" >> "$out/policy.toml"
  done
  "${RIGOR[@]}" structure --facts "$out/case" --policy "$out/policy.toml" --out "$out/result.json" > "$out/gate.log" 2>&1
  GATE_CODE=$?
}
tool holds '.shared.linked as $linked | [.units[0].linked[] | $linked[number] | select(.defined and .kind == "function") | [.name, .type]] == [["mode_decode", "_Bool (unsigned int, enum mode *)"]]' \
  "$out/facts/linked_mode.json" || fail "$CUR: the generated unit of the c_enum does not hold its decoder"
linked_gate blob mode user
[ "$GATE_CODE" = 0 ] && [ "$(rules)" = '["undecided-stack-address"]' ] && [ "$(nfind)" = 1 ] || fail "$CUR: the generated headers' declarations do not agree (exit $GATE_CODE)" "$out/gate.log"
echo "    blob.h and mode.h declare what the generated blob.c and mode.c define; only the info that the decoder has no facts of its own"
linked_gate blob hand
[ "$GATE_CODE" = 1 ] && [ "$(rules)" = '["declaration-type-mismatch"]' ] && [ "$(nfind)" = 1 ] ||
  fail "$CUR: the hand-written extern gave $(rules) (exit $GATE_CODE)" "$out/gate.log"
tool holds '.findings[0] | .name == "linked_blob_len" and .why == "type" and .type == "const unsigned int" and .definition_type == "const unsigned long"' \
  "$out/result.json" || fail "$CUR: not the finding of the hand-written extern"
echo "    hand.c: extern const uint32_t linked_blob_len -> declaration-type-mismatch (type), the definition is const unsigned long"

begin "WARM: an unchanged tree executes no action"
build_all "$out/build2.log" || fail "$CUR: buck2 build failed" "$out/build2.log"
WARM="$(executed "$out/build2.log")"
[ "$WARM" = 0 ] || fail "$CUR: $WARM actions executed on an unchanged tree" "$out/build2.log"
echo "    0 actions executed"

begin "an edit that changes one source re-runs that module's actions only"
sed -i "\$ s|\$| /* edited $(cat /proc/sys/kernel/random/uuid)-$$ */|" "$scratch/selfrec.c"
build_all "$out/build3.log" || fail "$CUR: buck2 build failed" "$out/build3.log"
n="$(executed "$out/build3.log")"
echo "    executed $n actions (the unit of that source; the join too when the unit facts changed)"
[ "$n" -ge 1 ] && [ "$n" -le 3 ] || fail "$CUR: expected a handful of actions" "$out/build3.log"

begin "WARM again"
build_all "$out/build4.log" || fail "$CUR: buck2 build failed" "$out/build4.log"
[ "$(executed "$out/build4.log")" = 0 ] || fail "$CUR: actions executed on an unchanged tree" "$out/build4.log"
echo "    0 actions executed"

echo "selftest/structure.sh: all checks passed (cold build: $COLD actions, warm: $WARM)"
