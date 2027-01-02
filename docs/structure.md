# Recursion and size limits from the clang AST (T011, backlog B1 and B2)

No recursion and small functions and files used to be prompt-only rules. They are findings now, with one table of limits
for every graded module (section "Rules" below: a function body of at most 20 lines and 20 statements).
`c_structure` (rules/structure.bzl) makes the facts on RE; `rigor structure` decides. Self-test:
`selftest/structure.sh`. `rigor grade` runs it (gate `structure`, docs/grade.md): its script runs the rule for every module,
so no BUCK file of a product defines a `c_structure` target.

## 1. `c_structure` (rules/structure.bzl, native/scan/structure_scan.c)
```
c_structure(name = "core_structure", module = ":core", deps = [...], kind = "c_library")   # also c_binary, c_test,
                                                                                         # c_fuzz, c_sim; a c_model has the kind c_test
```
The sources and headers are the module's own (#362): every module macro of `rules/c.bzl` defines `<name>_csrc`, whose
`CSources` provider holds the files the macro was given, and `c_structure` reads them from there (`facts_name` names
the module when its unit is a `<name>__facts_unit` or `<name>__lib`). The sources are compared with the objects the
module compiles, and a difference fails the build. A header-only module (no sources) has nothing to compile and gets
no target. Release platform only.

* **Per source, one action** (`c_structure_unit`): the pinned clang runs with the module's *exact compile command*
  (the argsfile Buck2 itself uses, same flags, same toolchain, as `c_mutants` does) plus
  `-Xclang -ast-dump=json -fsyntax-only -H`. Only that source and the module's headers are inputs, as in the real
  compile. The scanner reduces the JSON AST to a unit file. A node's children are its `inner` list, or its `array_filler`
  list: clang names the list after the label of the first child, so an initializer list with an array filler (a partial
  or designated array initializer) has all its elements there (#621). A node with any other key that holds an object
  or a list, outside the keys clang 19's JSON dumper writes, stops the scan.
  Clang puts two spaces for each level of nesting before every line of the tree, and has no option against it: up to 98 %
  of a tree is such spaces. The scan drops the spaces after a line break while it reads the compiler's output, so they
  are never in memory. A line break is never inside a JSON string (the reader refuses one there), so nothing else goes.
  A message about a place in that tree counts without these spaces and says so. A tree given with `--ast` is read as it is.
* **One join action** (`c_structure`): the unit files and the declared sources, checked against each other, in
  `structure.json`. A source without a unit, or the reverse, fails the build.
* Both are plain cacheable actions: an unchanged tree executes **0** actions; an edit to one source re-runs that
  source's unit and the join only.
* **Wrapper units (T048).** A source the dump never names is normally a blind scan and fails. The one exception: its
  text, read by the one lexer (#330: trigraphs, splices, comments as one space; a comment that
  never ends is an error) and with whitespace removed, is only `#include "..."` lines (annas-c `tests/kit.c`), and the dump
  has a location in each included non-system file. The included functions are reported under their own paths and the
  main file is listed in `files`. Any other token (a `#define`, a `#pragma`, a declaration alone, an `#include <...>`
  of a system header, an include that produced no location, an empty file) stays a `ScanError`.
* **GNU line markers (#324).** Before it believes the dump, the unit reads the real text of every file the compiler read
  outside the toolchain (the source, the `-H` list, the dump's files) and refuses a GNU line marker directive in any of
  them (`# N "file" [flags]`, also spelled `%:`/`??=`, spliced or with comments): a
  `ScanError`. Only the compiler writes such a marker; in a source file it could say "entering" a gate path for the
  product's own text (docs/product-checks.md "Line markers"). A standard `#line` is not refused here.
* **Every declared file (#331).** The join action also reads every source and header the module declares (the
  `--declared` files: `srcs` and `headers`) and refuses a GNU line marker in any of them:
  a header that only the san, msan, tsan or android compile includes is read by no unit. Both reads apply the rules
  over real product text. A header-only module
  has no target; `rigor grade` reads its headers itself (`refused-source`, docs/grade.md).
* **Directives after Unicode white space (#334).** The same reads refuse a directive whose start, up to the white space
  after its name, holds anything but a space, a tab, a form feed or a vertical tab: a Unicode space or a universal
  character name (rule `unicode-directive`). `clang -E` writes such a directive back as text,
  or fails, while the compile honours it (docs/product-checks.md "Directives after Unicode white space").
* **`#import` and `#include_next` (#353).** The same reads refuse a directive named `import` or `include_next` (rule
  `include-variant`): the compile enters the header, but the decoupling scan reads only `#include`
  (docs/product-checks.md "`#import` and `#include_next`").
* Not product code, so not reported: files under the toolchain's `--system-root`s, and the gate's own third-party
  libraries (path contains `/art/<gate cell>/third_party/`; a directory of that name in a product is not exempt).

### Facts format (`structure.json`, schema 4, 3, or 1; `rigor structure` accepts exactly this and nothing else, else exit 2)
```
{"schema":3,"label":"//pkg:name","kind":"c_library","deps":["//pkg:dep",...],"srcs":["pkg/a.c",...],
 "units":[{"src":"pkg/a.c",
   "files":[{"path","lines","bytes","longest_line"}],          // every file the compiler read, src included
   "functions":[{"name","key","static","file","line","end_line","body_lines","split","macro",
                 "params","nesting","cyclomatic","statements",
                 "calls":[{"to","fp_args","line","lib"?,"passes"?,"opaque"?}],   // direct calls, macros expanded
                 "indirect":[{"file","line","type"?}],          // calls through a value, with the pointee's type
                 "refs":[{"to","file","line","type"?,"kept"?}],  // the function's address is taken here
                 "type"?, "conversions"?:[{"file","line","kind","types"}]}],
   "refs":[{"to","file","line","type"?,"kept"?}],                // the same, outside every function (tables)
   "conversions"?:[...],                                        // function-pointer conversions outside functions
   "names":[N,...],"declared_types":[N,...],"linked":[N,...]}],  // places in the lists of `shared`, counted from 0
 "shared":{"names":[ROW,...],"declared_types":[ROW,...],"linked":[ROW,...]}}
```
* **Shared rows (schema 3 and 4).** Every unit repeats the declarations of the headers it reads, so the join action writes each distinct row of
  `names`, `declared_types` and `linked` once, in `shared`, in the order of its first use, and a unit lists the places of its rows, in the
  order that its scan gave them. Products with `[rigor] house_rules = yes` (passed by `rigor grade` when `[global] house_rules` is non-empty,
  including `c_test` and `c_fuzz` targets but not generated units, and by `tools/debt_scan.sh --policy`, which asks `rigor` whether
  `[global] house_rules` is non-empty and exits 2 on an unreadable or invalid policy) write schema 4, with `"house_rules": true` on scanned units
  and `house_facts` shared in `shared`. Products without it stay on schema 3 with no new fields or rows. The judge refuses a covered non-generated
  unit without `"house_rules": true` (exit 2). The rows are those of the units, whole: the rules below speak of a unit's rows, which the reader
  puts back.
  A file has `shared` exactly when its schema is 3 or 4; `shared` holds the three lists in schema 3 and adds `house_facts` in schema 4, and every
  unit has all three (and `house_facts` in schema 4). Each of these is exit 2: a
  missing or an unknown list, one that is no list, a place that is no integer from 0 to the last row, and a row that no unit lists. So facts
  that lost their table or a part of it never read as "no names".
  In a file of schema 1 the rows stand in the units themselves and there is no `shared`: the record of a `c_wasm`, which has no
  units (`rules/grade_first.bzl`), the trimmed facts of `tools/debt_judge.sh` and older facts.
The keys marked `?` (T063; `lib`, `passes`, `opaque` T106) are optional so that older facts still read; see "Function types" below.
* `key` names a function: the link name for external linkage (`mangledName`: an `__asm__("x")` label is honoured,
  an `alias` attribute resolves to its aliasee); `static:FILE:NAME` for a static function.
* `body_lines` runs from the line of `{` to the line of `}`, both included; `null` with `split: true` when the
  body is not within one file. `macro: true` when the body is written in a macro (the larger of the macro's text and
  the expansion site is measured).
* `nesting`: depth of control statements (`if for while do switch`; `else if` is flat) and of bare blocks and
  statement expressions; the body is depth 0. `cyclomatic`: 1 + `if for while do case ?: && || goto`.
  `statements`: statements in the body, nested ones included (an unbraced `if (x) f();` counts both). The statement
  that follows a `case`, `default` or label counts too, whatever it is (`case 1: f();` counts both; #544); a block there
  counts its statements, as the block of an `if` does. A case value and an attribute (`__attribute__((fallthrough));`
  counts its empty statement) are not statements.
* `calls[].fp_args`: the call passes a function, or a value of function-pointer type, along.
* `refs[].kept`, `opened_records`, `held_records` and `called_outside` (all optional for older facts): what code outside of the product may call.
  `kept` lists the records around the place where the function stands by name in an initializer: each is a `struct` that a file of the product defines. For
  the function that `pthread_create` is told to run it is `["pthread_create"]`. `opened_records` are the records that the unit sees as something else, so that
  a function may leave them unseen: a cast between a pointer to the record and any other type, `void *` included, in either direction; a member with a function
  that is read for anything but a call, a comparison or an assignment to it (`&table.send` too); a field of a `union`; an argument without a declared
  type (`...`, `()`), `va_arg`, and an expression of a kind that the scanner does not know. `?` stands for a type that cannot be read. Only a record
  that may hold a function by value is listed. `held_records` are pairs, one after the other: a record, and a record that it holds by value.
  `called_outside` are functions of the unit that an alias or a header outside of the product names too.
  The product *hands out* a function F when a `ref` to F has no `kept`, or one with an opened record (all are opened by a `?`, and a record that is opened
  opens what it holds); when `called_outside` names F; when F is not static and no file with facts calls it or takes its address; and when a file with
  a declaration that no facts define (`linked`) declares F. The records that such a file names are opened. Facts without `kept` hand out every function
  whose address is taken. The facts of one run come from one scanner: older facts beside newer ones do not say what they open.
* `indirect[].source` and `callback_slots` (#263, both optional for older facts): where a called function pointer comes from.
  `{"kind":"const-table"}`: a field or element of an object defined const, or a const function-pointer variable, with static storage
  (file scope, `static`, or an `extern` declaration: a definition elsewhere that is not const is the
  `declaration-type-mismatch` finding of #578, so the declaration's const holds; `_Thread_local` is not, as each thread's copy is writable memory, so it is `mutable`). A subscript is looked through
  only on an array itself, not on a pointer: `static const handler *const view = (const handler *)slots; view[0]()` reads
  the writable `slots`, so it is `mutable`. The index is not bounded here: an index past the table is the bounds check's
  job in the sanitizer build. The
  variable itself must be const: a `const` field of an object that is not (`static struct held { handler const f; } h;`)
  is `mutable`, as the whole object can still be written. A field reached through a union member on the way is `other`:
  a union holds what its other members wrote.
  `{"kind":"port","tag","field"}`: a field read through a pointer to const (`const struct clock_port *p; p->now()`), `tag`
  the struct tag of the pointer's target (typedefs resolved). A port may sit one or more members deeper, reached by `.`
  only after the `->` (`const struct tls *o; o->cfg.wall.now()`): `tag` is then the record that holds the field
  (`wall`'s struct tag), so it is declared like a direct port. A subscript or a union member on the way does not make a
  port. `{"kind":"parameter","name"}`: a parameter of the calling
  function that the function only reads; one it assigns or whose address it takes is `mutable`. `{"kind":"mutable"}`: a field of a non-const object, a non-const variable, or a const object without static
  storage (`const struct ops o = {.f = fp}; o.f()`: its initialiser runs on every call). `{"kind":"other"}`: anything else
  (a call result, a conditional, any explicit cast, `*` of a pointer to a function pointer). Only parentheses, the
  implicit load and function-to-pointer conversions, and `*` of a function pointer (`(*cb)(x)`) are looked through:
  `static handler *const holder = &slot; (*holder)()` reads the mutable `slot`, so it is `other`, not `const-table`.
  `unmarked_results` and `discarded_results`, each present when a unit has any: `file`, `line`, `name` of a header's
  function whose result may be ignored, and of a cast to `void` that drops a result (`missing-warn-unused-result` and
  `discarded-result` below).
  `pointer_moves` and `pointer_calls` of a function, each present when it has any (#857): where its pointers go, read from
  clang's syntax tree with the local copies resolved (`kept-stack-address` below). A move is `file`, `line`, `from`, `into`.
  `from` is `parameter N` (what the caller handed in, counted from 0), `local D NAME` (the address of an automatic object
  declared D blocks deep; 0 is a parameter's own object), `result C` (what call C returned), `static` or `unknown`; with
  `through` before it, a pointer that was read out of memory reached that way. `into` is one of these places, `argument C N`
  or `return`. `unknown` says that the scanner cannot tell: a pointer made from an integer or by `va_arg`, inline assembly, an
  atomic builtin. A call is `file`, `line`, `call` (its number C), `to` (the key of the callee, empty for a call through a pointer) and `type`.
  `return_conventions`, present when a unit has any: `file`, `line`, `name`, `kind` and `type` of an exported function whose
  result is a plain signed integer (`integer`), a `bool` without a predicate's name (`bool`), a struct with an enum behind its first
  member (`member`, `type` is the enum), or a signed value that is a negative literal in a `return` (`negative`); `return-convention` below.
  `page_totals`, present when a unit has any: `file`, `line`, `name` and `kind` of a page of a list whose total nothing looks at
  (`unread`, `name` is `variable.member` and `line` the first call that gets the page) and of a call of `first_page_only` of `rt/first_page.h`
  (`stated`); section 2b below.
  `count_results`, `count_loops` and `plain_loops` of a function, each present when it has any: section 2c below. A result is `room` (the parameter
  that is the room, counted from 0), `kind` (`within`, `past`, `given`: within when parameter `at` is, `call`: whatever the function `to`
  answers for its parameter `at`, `signed`: the same where a number below zero does no harm, `minus`: a number below zero, as for an error), and `held`, the arguments of that call that are shown to be within the room (`2`, or `2=1`: argument 2 is when the
  function's own parameter 1 is). A function whose result is not shown has no row. A loop is `file`, `line` and `call` of the call that got the list,
  `name` of the list, and `kind` (`within`, `past`, `unshown`, `call`, `signed`), `to`, `at`, `held` as before. `plain_loops` is `file` and `line` of the first such
  loop that a second, much simpler search finds. Files of schema 2 were written before the scanner knew these facts: they are refused, not read as "no such loop".
  `callback_slots`, present when a unit has any: the names a module may declare as callbacks,
  `tag.field` for each function-pointer field of a tagged struct or union the product defines, `function:parameter` for each
  function-pointer parameter of a function it defines (by the function's name only: two `static` functions of one name in
  different units of a module share the slot). A record named by a typedef has slots under the typedef's name too
  (`typedef struct { ... } clock_port;` gives `clock_port.now`), as a port reached through `const clock_port *` is
  named. A record with neither a tag nor a typedef has no slots: calls through it cannot be declared. Records of the gate, of the system and of vendored
  libraries have no slots.
  Const is read from the object's own qualifier: for a function pointer, the qualifiers after the innermost `(*` of its
  declarator (`int (*const)(char *const)` is const, `int (*)(char *const)` is not: the second `const` is the parameter's).
  A type the scanner cannot read this way is not const.
* `declared_types` and `gate_files` (T047, both optional for older facts): the scanner records, per unit, the type as the
  product spelled it (clang's `qualType`, typedefs not resolved; for a redeclared function clang gives the later
  declarations the function type, so the return type, of the first one, while each parameter keeps its own spelling)
  of every struct or union member, file-scope object, typedef, and the return type and
  parameters of every function with external linkage: `{"file","line","name","where","type"}`, `where` one of `member`,
  `object`, `param`, `return`, `typedef`, a parameter named `<function>#param<N>`. A `type` of more than 16,384 bytes is exit 2: stripping
  nested `_Atomic(...)` costs time in the square of its length (#426). Declarations of the toolchain's headers, of
  gate-owned third-party libraries and of the gate's own header trees are not the product's. `gate_files` lists the include
  names (`rt/platform.h`) of the files the compiler read from the gate's own header trees (`--gate-marker`, computed from
  `gate//rt:require` and `gate//ctest:ctest` like `rules/facts.bzl`; never from a file name, so a product's own `rt/platform.h`
  is not it). The facts carry no verdict; the judge decides.
* `catalogs` (#516, only in a unit that has one): every object of the unit that holds an `ev_catalog`, as
  `{"file","line","object"}`, for the `catalog` judge's `catalog-unlisted` (docs/catalog.md). It is a variable definition
  (not an `extern` declaration) whose type resolves to `struct ev_catalog`: through typedefs, arrays and `__typeof__`, and
  through the members of a struct or union, with a tag or without. It is also any brace initializer that clang types as an
  `ev_catalog`, listed under the object it initializes, or under the function for a compound literal in a body. The type is
  the one clang gives after preprocessing. Pointers and parameters define no catalog. Places in the toolchain's or the
  gate's own files are not the product's.
* `catalog_casts` (#516, only in a unit that has one): `{"file","line","kind","type"}` for the `catalog` judge's
  `catalog-cast`. `kind` is `cast` for a conversion to a pointer to a type that holds an `ev_catalog` or an `ev_entry` from
  another pointer or an integer (not from a null pointer constant), and `size` for a `sizeof` or `_Alignof` of a type that
  holds an `ev_catalog` outside the initializer of a catalog definition. `type` is the type converted to or measured.
* `linked` (rigor-c only, optional for older facts): every declaration and definition of a function or object with external
  linkage in a product file of the unit (a dep's header, read through its header tree, is that dep's file), with its
  canonical type. The source a gate generator writes (`c_embed`, `c_enum`, `c_catalog`, the glue of a `c_event_module`)
  is a unit of its module too: scanned with `--only-facts linked`, marked `"generated": true`, every other list empty, so
  the definitions it makes are compared and nothing else of it is judged (a `c_embed`'s bytes sit in the `#else` of
  `#ifdef RIGOR_SCAN_TYPES`, which that scan defines: the array keeps its declared size, the dump stays small). The form:
  `{"file","line","name","kind","defined","type"}`, `kind` `function`, `object`, `struct`, `union`, `enum` or
  `typedef`. A `struct`, `union` or `enum` row is a complete definition of a tag outside a function, always `defined`. A
  `typedef` row is a struct, union or enum with no tag, under the typedef that names it. A linked type names such a struct by its typedef name (`void (struct item *)` for `item *`), the way it names
  a tag, so a `typedef` row is compared with the tag rows of the same name as well. Otherwise a function that takes
  `item *` in one unit and `struct item *` in another would pass. The cost is that a typedef name and an unrelated tag
  spelled alike are compared too, though C keeps them apart (fail closed). Its `type` is its members in order,
  `struct { TYPE NAME; ... }` with ` : WIDTH` after a bit-field, and an anonymous member or a member of a struct with no tag
  written out the same way. An enum is `enum { NAME = VALUE; ... }`, each enumerator with its value (an enumerator without
  one counts on from the one before). The layout clang's AST shows is written too: ` packed` (the attribute), ` pack(...)`
  (`#pragma pack`), and ` aligned(N)` after a member or the record (`_Alignas` or the aligned attribute). When clang's AST
  does not hold the value (the pack, or `_Alignas(TYPE)`), the place of the member or the record stands in for it, `?
  FILE:LINE`. `FILE` is the name the file is shown by in facts, never a machine path:
  - a product file, relative to the product root;
  - a header read through a header tree, by its include name;
  - a generated header, by its output-tree path with the configuration hash as `~`, and below the working directory
    when clang names it by an absolute path (scan case `linked-tags-places`).

  A definition in one header then reads the same in every unit, and two definitions written in different places
  always differ (fail closed). A file of another cell is the gate's and is not a row. A fixed underlying type of an enum is a clang extension, which the sealed flags
  refuse. Only a tag that the type of a function or object row of the unit reaches is a row, through members, pointers,
  arrays and typedefs, one tag after another (scan cases `linked-tags-reached`, `linked-tags-kinds`). A struct that only
  static code and locals use cannot pass between units without a conversion, and a conversion of a work record is a
  `field` use of the contract (`events.md`). `type` is clang's type read into a tree
  and printed back as C: typedefs expanded (a typedef spelled twice must read the same both times), integer words in one
  spelling (`long int` is `long`, `unsigned` is `unsigned int`; `char`, `signed char` and `unsigned char` stay three),
  `bool` written `_Bool`, enum and struct tags kept, `const`, `volatile`, `restrict` and `_Atomic` kept at every level, a
  parameter's own `const`, `volatile` and `restrict` dropped and a parameter of array or function type written as the
  pointer it is (C17 6.7.6.3), those of a return type dropped too (C17 6.7.6.3), but a top-level `_Atomic` kept on both (it
  can change size and alignment: an `_Atomic` struct of three `char` is 4 bytes, aligned to 4; scan case `linked-types`),
  attributes kept as written (a vector type is not its element), and `()` kept apart from `(void)`. `null` when the scanner
  cannot read the type: a `typeof`, a name it does not know, an array whose size is not a number. `defined` as in `names`,
  and a function with `alias` is defined (an asm label does not rename a row: such a declaration stays under its C name).
  Decided by `declaration-type-mismatch`.
* Every line number is computed from the byte `offset` of the dump and the bytes of the real file, and checked
  against the dump's own `line`; a disagreement, an offset outside the file, a dump that never names the source
  (blind) or a function definition the walk did not account for fails the build.

## 2. `rigor structure --facts DIR --policy products/<p>/policy.toml [--out F]`
`DIR` holds one `*.json` per module (a stray file, a symlink, an empty directory, two files for one label or a
malformed file is exit 2). The policy names the modules (`[module."//core:core"]`); its keys (`allow`, ...) are not
ours and are ignored. There are no rigor levels (#31): every module the policy lists is graded against the one table
below. Tests and fuzz targets (kind `c_test`, `c_fuzz`) must be present; only the test table below applies to them.
Exit 0 / 1 / 2 like every other gate; the result file is replaced by a FAIL on an internal error.

### Function types (T063): which call can reach which function
The untyped rule (any call through a value reaches any address-taken function) made ports-and-adapters code
unfixable: every port is a table of function pointers and every adapter calls another port. A call through a value
of function type T can only reach a function of a type compatible with T (C11 6.5.2.2p9: calling through an
incompatible type is undefined), unless the program converts a function pointer between types. So:

* **Canonical type**: clang prints typedefs resolved only at the top (`desugaredQualType`;
  `size_t` inside a parameter list stays `size_t`), so the scanner expands every typedef of the translation unit
  itself (a name defined two ways is *unknown*), drops parameter names and **all** qualifiers (looser than C:
  `const void *` and `void *` are one type here, which can only add edges; `_Nonnull`, `_Nullable`, `_Nullable_result` and `_Null_unspecified` too),
  writes `bool` of `<stdbool.h>` as `_Bool` (clang prints `bool` once the source has raised a warning, also one that is off,
  and `_Bool` until then; a typedef of the product named `bool` is expanded like any other, and one inside a function makes `bool` unknown in that source), unifies integer spellings
  (`long unsigned int` = `unsigned_long`) and writes `enum X` as the token `enum`, which is compatible
  with any integer type (C11 6.7.2.2p4). A canonical function type is `RET ( P , P )`, tokens separated by
  single spaces. A function-pointer typedef is substituted with its stars in the right place (`cb *` is
  `int ( * * ) ( int )`). Anything the scanner cannot read (array typedefs, unnamed aggregates, `typeof` and `typeof_unqual` of an expression, an ambiguous
  typedef) is `null`: unknown, which matches everything.
* **Call site** `indirect[].type`: the pointee function type of the callee expression. **Function** `type`: the type
  of its definition; `refs[].type`: the type of the *declaration* the address was taken from (a declaration in
  another file may disagree with the definition; both count).
* **Compatible**: equal after canonicalisation, enum matching integers; unknown,
  unprototyped (`int ()`) and variadic types match everything.
* **Conversions** (`conversions[]`, per function and per unit): `cast` (an implicit or explicit cast that changes the
  type, or goes between a function pointer, or a pointer to one, and `void *`, an integer or another type;
  `FunctionToPointerDecay`, `LValueToRValue`, null pointer constants such as `NULL`, and `(void)` are not), `union` (a union with a function
  pointer, or a struct holding one - an unnamed struct or union member included - and a member of another type), `copy` (`memcpy`/`memmove` between objects of two
  different types, one of them holding a function pointer, which includes copying it into a byte buffer), `vararg`
  (`va_arg` of a function pointer type). Each lists the canonical function types involved, or `null` when the
  scanner could not tell. A pointer to an array whose element holds no function pointer at any depth (integers, pointers to objects, records
  whose every member is read, also through a typedef) is data and converts nothing; with any other element it stays `null`.
  A type, also the member of a union, is data only when every step of reading it succeeded (`native/scan/data_types.c`), and `null`
  otherwise: a name with a byte outside `[A-Za-z0-9_]`, a record without a definition or without members in the syntax tree, a spelling
  the scanner does not know, and an unnamed record that is not the only one at its place (a macro that writes two, a header included twice).
  A cast between two types that read the same is one of a type to itself only when no part is unnamed and each tag has one definition.
  Two limits: a plain pointer to a record that holds a function pointer lists nothing, neither
  when it is converted to a pointer to data or to an array of data nor when the record is copied with `memcpy`; and a second `struct` of one tag that is
  defined inside a cast, a `sizeof`, a compound literal, `va_arg` or a parameter list is not in clang's syntax tree, so its tag is read as the other definition.
* **Fail closed.** A call site is *untyped*, and reaches every address-taken function as before, when: its type is
  unknown, unprototyped or variadic; its type is compatible with a type any conversion involves (both ends of a
  cast, so `f` cast `long(long)` to `int(int)` makes both types untyped); any conversion has `null` types; any
  function or unit lacks its `conversions` list. An address-taken function of unknown, unprototyped or variadic type
  may be reached through any pointer type. Each untyped call through a value is reported as info
  `indirect-untyped-fallback` with its `reason`. Facts with no conversion list anywhere (made before T063) are the
  untyped rule everywhere, silently. Callbacks handed to outside code (`callback:qsort`) are always untyped, except
  those handed to a gate-owned vendored library (next section).

### The function of a new thread
`pthread_create` of the system's `<pthread.h>` runs the function of its third argument and no other. So a call that names that function there
(`pthread_create(&id, attr, runs, arg)`) is written down as a call of `runs`, and every rule follows it: `recursion`, and a way back through an ops table.
When the third argument is anything else (a parameter, a member, `a ? b : c`), or when another argument holds a function, the call keeps the rule for
outside code: it may reach every address-taken function. So does a `pthread_create` that the product declares itself.

### Callbacks into gate-owned vendored libraries (T106)
Outside code such as libc may call back any address-taken function, so `qsort(.., cmp)` keeps the conservative
rule. A **gate-owned vendored library** (`gate//third_party/<lib>`, e.g. mbedTLS) is different: it is pinned and
reviewed by the gate, and the only product functions it can ever call are the function values the product handed
to it. The mbedTLS API *requires* such registrations (`mbedtls_ssl_set_bio`, `mbedtls_ssl_conf_rng`,
`mbedtls_platform_set_time`, `mbedtls_platform_set_calloc_free`), and the owner ruled (2026-11-08) that documented
third-party API requirements are an allowed exception class, so these are decided precisely:
* **Scanner.** A call whose callee the translation unit declares in a vendored library's header (a path under
  `/art/<gate cell>/third_party/<lib>/`; a function the product declares itself is never a library's) carries three
  more keys in `calls[]`: `lib` (the directory name `<lib>`), `passes` (the keys of every function named inside an
  argument: bare, with `&`, cast, or inside a struct initialiser or compound literal; the callee of a nested call is
  called, not handed over) and `opaque` (an argument of function-pointer type that is not a plain function name: a
  variable, a table element, a call result; a null constant is not). The three keys come together or not at all.
* **Rule.** For a library L, the possible call-backs are exactly the product functions in `passes` of **any** call into
  L anywhere in the product (L may keep a pointer from one call and use it from a later one). A function C of that
  set that reaches, by direct calls, any call into L (C itself included) is `indirect-cycle-possible`: L may call C
  from that call. A callback that reaches no call into L, and a registrar that is address-taken and reaches the
  registration, are no finding. The finding names `path`, and `sites` as `file:line callback:CALLEE (library L)`.
  It is an error.
* **Fail closed.** A call with an `opaque` argument keeps the old rule for that call (the `callback:` site) and is
  reported as info `indirect-untyped-fallback`. Older facts carry no `lib` keys: the old rule, silently. libc and any
  other code outside the product keep the conservative rule, `pthread_create` aside (above).
* Why no real cycle passes: a cycle through a value needs a call through a pointer holding F. In defined C that
  pointer's type is compatible with F's (typed edge, kept), or it was converted from F's type (a cast, union, copy or
  `va_arg`: recorded, both types untyped), or it passed through code the product does not define (callback, kept).
  What is left is undefined behaviour in C itself (see the limits).

### Declared callbacks (#263)
A module's policy table may list `callbacks = ["clock_port.now", "list_sort:compare"]`: a port, as the struct tag and the
field (`tag.field`), or a parameter, as the function and the parameter (`function:parameter`). A call through a
pointer read from a const table with static storage needs no entry; a call through a port (a field read through a pointer to
const) or a parameter needs one; a call through anything else is `fnptr-not-constant` whatever the policy says. An entry of
another form, or one that names a slot no unit of the module defines (`callback_slots` above), is a policy error (exit 2).
A whole record, `clock_port.*`, declares every function-pointer field of a record the product defines at once: the
declaration accepts the record as a port, and const comes from the access, as for one field. A record of the gate, the
system or a vendored library has no such slot, and naming one is a policy error (exit 2). `stale-callback` reports a
`.*` entry when no call goes through any of its fields. A parameter or field declared as a pointer to a function typedef
(`class_fn *in_class`, with `typedef int class_fn(int);` in the unit) is a slot like any other function pointer.

### Rules (`native/src/structure_judge.c`; the limits are gate-owned, in `structure_rules.c` and, for tests, `structure_tests.c`)
One table for every graded module (#31, owner decision 2026-11-29); there are no levels:

| function body | file | params | nesting | cyclomatic | statements\* | longest line\* |
|---|---|---|---|---|---|---|
| 20 | 500 | 4 | 3 | 10 | 20 | 160 |

The function body is measured from the line of `{` to the line of `}`, both included.
\* Not in the task's table. They close two ways round the line limits: a body or a file packed into few long lines.
`statements` equals the line limit, so formatted code meets the line limit first. A function over a limit is judged
once, even when several modules' units contain it (a function in a shared header). A function defined at more than one
place (`duplicate-definition`) is judged at each definition, under the module that holds it, so no body hides behind
another of the same name (#585).

Tests and fuzz targets (`c_test`, `c_fuzz`) have their own table (#262, owner decision 2026-11-29). The rules and
findings are the same (`function-length`, `statement-count`, ... and `split-function-body`), with the test's label as
`module` and the test limit as `limit`:

| function body | file | params | nesting | cyclomatic | statements | longest line |
|---|---|---|---|---|---|---|
| 30 | 500 | 4 | 3 | 10 | 30 | 160 |

A test function or file is one that no graded module's unit reads: a function in a product header that a test includes
is judged once, with the product table, under the product module. A test function (its key and file) and a test file are judged once, under the first test by label that reads
them: a helper source that several tests compile is one finding. Of the rest of this section only `kept-stack-address`, `returned-stack-address` and `undecided-stack-address` judge tests (section 2a).

| Rule | When |
|---|---|
| `comment` | error (opt-in via `[global] house_rules`): a `//` or `/* */` comment in a product file under a checked prefix (not overridden by a longer `house_rules_exempt` prefix). Checked code speaks through names, types, and tests rather than comments. Fields: `module`, `file`, `line`, `name` (`//` or `/* */`). Collected when `structure_scan unit` receives `--house-rules yes`. Not seen: headers that no source includes. Counted baseline by `module` and `file`. |
| `count-loop-unread` | error: `plain_loops` has a loop of a function for which `count_loops` has none: the rule sees nothing where there is something. Section 2c. Fields: `module`, `file`, `line`, `function` |
| `count-past-room`, `count-not-shown` | error: a loop reads a list up to a count that a call gave back, and the count goes past the room of the list, or nothing shows that it does not. Section 2c. Fields: `module`, `file`, `line` (the call), `name` (the list), `callee`, `open` (the function whose count is open) and `why` (`counts on`, `not shown`, `no body`). `no body` is information when a dependency has no facts (`missing-dep-facts` is the error then) |
| `declaration-type-mismatch` | error: a declaration with external linkage that does not match its definition, in any graded unit of the product (`c_test` and `c_fuzz` targets are not graded, so a declaration only test code makes, or a fixture library only a test links, is not compared). Two units can each compile cleanly while one declares `f(ev_out *)` and another defines `f(struct mirror *)`; no cast is written anywhere, and C makes the call undefined. `why` says which: `type`, a declaration whose canonical type (`linked`, above) is not that of a definition of its name that a program links with it (two modules are linked when one module reaches both through `deps`, a module reaching itself, so a test helper that each target defines its own way is compared only within its target; qualifiers count; an unsized array declared against a sized definition of the same element type agrees, nothing else does; two definitions are not compared with each other); `undefined`, a declaration whose name no graded module defines (a declaration in a product header whose only definition is in a `c_fuzz` or a `c_test` stays `undefined`; not when a program that links the declaring module also links a dep without structure facts, as a module whose structure build failed (`structure-build-failed`, `missing-dep-facts`) or a `c_embed` outside a `tools/debt.sh` run: the definition may be there, and that dep is reported already); `unread`, a declaration or definition whose type the scanner could not read, so that it cannot be compared (fail closed); `members`, a struct, union or enum tag (or a typedef name of one with no tag) defined with other members (their names, types, order, bit-widths or layout, enumerators and their values, or `struct` against `union`) in two units that a program links together (a tag that some function or object of each reaches, `linked` above), one finding per definition against the first other one in the same order as the rows, so both sides are reported: one unit may keep a handle where another reads an integer through a pointer of the same tag, and a function's type names the tag alone. Fields: module, file, line, name, kind, type, why, and for `type` and `members` `definition_file`, `definition_line`, `definition_kind`, `definition_type`. The definitions a gate generator writes (`c_embed`, `c_enum`, `c_catalog`, the glue of a `c_event_module`) are facts of their module (`linked`, above), so the declaration in the generated header and a product's own declaration of a generated symbol are both compared with the real definition. A header in the output tree is not left out for where it is: a product can name only the gate's macros (`buckfiles`) and only plain `.c` and `.h` files in `srcs` and `headers` (`rules/c.bzl`), so it has no rule of its own that writes a header, and every header it reads through a header tree is reported as the product file or generated header it is. A `c_wasm` links its `deps` without facts of its own: the grade gives it a structure record of kind `c_wasm` with the `deps` that have structure facts and no `srcs` or `units` (a record of that kind with either is refused), so two libraries that only a `c_wasm` links together are compared too; no other rule reads such a record. Tests: the judge cases `struct-declaration-type-mismatch`, `struct-declaration-undefined-unknown` (a dep without facts), `struct-declaration-type-mismatch-wasm`, `struct-wasm-with-units` and `struct-tag-members` (the pair above, a tag defined alike, two tags, `struct` against `union`, two units of one module, a module that links with neither, an enum, a typedef name, and a typedef name against a tag of the same name), the scan case `contract-uses` (`_Bool`, an unsized array), the scan cases `linked-tags-reached` and `linked-tags-kinds`, and `selftest/structure.sh` (a `c_embed` whose header agrees with its generated definition, and a product's hand-written `extern` of the same symbol with another type, `why` `type`). |
| `discarded-result` | error (#76, ERR-01): in a graded target (not `c_test`/`c_fuzz`), a cast to `void` whose operand drops the result of a direct call to a function the product declares or defines, `static` ones included. The operand counts as dropped through parentheses, casts, unary and binary operators, either result of `?:` (not its condition), both sides of a comma, the right side of `&&` and `\|\|` and the last value of a statement expression; a result that is assigned, passed to a call or tested is read. The cast may come from a macro of the product. Fields: `module`, `file`, `line`, `name` (the callee). A module may drop the results of the functions its policy names, `discardable = ["kv_log"]` in its own table (the caller's); an entry that is not a function name is a policy error (exit 2). Clang refuses the bare statement `kv_put(k, v);` through the attribute (`missing-warn-unused-result`). Not seen: a call through a function pointer, a cast written by a macro of the gate, the system or a vendored library, a result of a library function or of the generated glue of an event module (`counter_emit_added`), a bare statement call of a `static` function or one declared only in a `.c` file without the attribute, and a result stored in a variable and never judged. Tests are not judged: a header's attribute already refuses a bare call there, and a test may call a function for its effect alone, so the cast says that in the test's own text |
| `duplicate-definition` | one external function defined twice in one program or in the libraries |
| `file-length`, `line-length` | every file the compiler read (headers too) over the limit |
| `fnptr-not-constant` | error (#263, MNT-06): a call through a function pointer whose `source` is not `const-table`, and is not a `port` or `parameter` the module declares in its policy `callbacks`. `mutable` and `other` cannot be declared: the code changes, or the baseline carries them. A call whose facts have no `source` is reported with the source `unknown`. Fields: `module`, `function`, `file`, `line`, `source`, and `callback` (the name to declare) for a port or a parameter. Tests and fuzz targets are not judged |
| `function-length`, `parameter-count`, `nesting-depth`, `cyclomatic-complexity`, `statement-count` | over the limit; the finding names the function, `value` and `limit` |
| `included-non-header` | a unit read a file that is not a `.h` |
| `indirect-cycle-possible` | error: module M takes the address of one of its own functions F, some function G of the product makes a call through a value *or passes a function pointer to code the product does not define* (`qsort(.., cmp)`: that code may call back), F reaches G by direct calls (F = G included), **and the call can reach F by type** (below). Stricter than the minimum reading: G may be in any module. The finding names `path`, the direct calls from F to G. When no such G exists for F and F starts a thread (F reaches a `pthread_create` by direct calls), the search goes on through the calls through a value on the way, each to every function whose address any module takes and that it can reach by type, and through the calls of functions that the product does not define (libc, a library, generated code without facts; with a function pointer among the arguments or without), each to every function that the product hands out (section 2). The nearest way back to F is the finding: `path` then holds every function on the way and `through` the calls through a value, or `outside:` and the function called, between them. A callback handed to a gate-owned vendored library is decided by the library rule instead (above): C is a function passed to the library, G a call into it. |
| `indirect-untyped-fallback` | info only: a call through a value that the type rule could not resolve, with the site and the `reason` (below), or a call into a vendored library with an argument of function-pointer type the scanner cannot name. Not for a callback handed to other outside code, which keeps the untyped rule by design. |
| `kept-stack-address` | error (#857, MEM-06, UB-04): a call hands the address of an automatic object to a parameter that is kept after the call: stored in static storage, stored in the object that another parameter points to when that object is static or belongs to the caller's own caller, handed on to a function that does one of these, or handed to a function that a library's `REGISTRATION_CALLS` lists. Section 2a. Fields: `module`, `function`, `file`, `line`, `name` (the object), `callee`, `parameter` (from 1), `into` and `path` (each call on the way, and the store). Tests and fuzz targets are judged too |
| `macro-defined-function` | the body is written in a macro. Same as `unmutated-function` in `rigor mutants` |
| `macro-in-source` | error (opt-in via `[global] house_rules`): a preprocessor directive other than `#include` or a header's 3-line include guard (`#ifndef G` / `#define G` first, `#endif` last, every non-directive token strictly between them, `.h` only), or a `_Pragma` token outside literals and comments. Preprocessor logic hides what the compiler checks. Fields: `module`, `file`, `line`, `name`. Not seen: `ctest` macro names outside tests and headers that no source includes. Collected when `structure_scan unit` receives `--house-rules yes`. Counted baseline by `module` and `file`. |
| `magic-literal` | error (#269): an integer or floating literal other than 0 and 1 (in any spelling: `0x0`, `1u`, `1L`, `0.0`, `1.0`; `-1` is a negated 1) in a graded target (not `c_test`/`c_fuzz`). A `c_library` whose every source is under a `tests/` directory at any depth (a test kit or fixture library, `lib/x/tests/kit.c`) is not judged for this rule (owner decision 2026-12-06); every other rule of the product table still applies to it. A module that mixes such a source with others, or a module of another kind (a `c_binary` under `tests/`), is judged in full. A number gets its name from an enumerator or a const-qualified object (the object itself: `const` anywhere among its own qualifiers, `volatile const int`, `const _Atomic int`, `int *volatile const`, or through a typedef; `const int *` and `_Atomic(const int *)` are not); a `#define` gives no name to the number in its body. Allowed places: the initialiser of a const-qualified object when the literal is the whole value (casts, parentheses and a unary minus around it allowed) or a whole element of its initialiser list, nested lists included (a `static const` table included; a mutable table is not; `const int scaled = n * 37;` is reported), an enumerator, an array bound (a type, never a literal of the tree), a bit-field width, `_Static_assert` and attributes such as `_Alignas`. Case labels are reported. Character and string literals are not checked. A literal is judged where it is spelled: in a product `#define` body it is reported at the define, once, whatever expands it; in a gate, system or vendored header it is not reported. A literal that the preprocessor makes (a `##` paste, `__LINE__`, `__COUNTER__`, `__INCLUDE_LEVEL__`) has no such place; it is reported at the expansion point in product code when the text written there (the macro name and its argument list, comments and strings skipped) holds `##`, one of those three, a number equal to the literal (`WIDEN(43)` with a pasting system macro), or a product macro whose definitions do, through every definition of each name (an `#if 0` one included) and through any number of product macros (past 256 levels it is reported). A name from a gate or system header written alone, such as `INT64_MAX`, stays a name, and so does a gate or system macro whose argument list holds none of these. The scanner records `magic_literals` per unit (`file`, `line`, `value`, the value as clang computes it, so `0x10` is `16`), only when there is one; one finding per module, file, line and value, charged to every graded module that read a header. It can be baselined, counted, by module and file. Known limits, none of which is reported: a value computed only from 0 and 1 (`(1 + 1 + 1)`), because each operand is an allowed literal; an array bound written inside a type name, also in an expression (`sizeof(char[23])`), because a bound is part of a type and not a literal of the tree; and a character literal used as a number (`'\x2b'`). Canaries `magic-literal-threshold`, control `magic-literal-named-green`. |
| `missing-warn-unused-result` | error (#76, ERR-01, MNT-10): a function whose result is not `void`, declared in a header of a graded target (not `c_test`/`c_fuzz`), prototype or `static inline`, without `__attribute__((warn_unused_result))`. The fact is the attribute in clang's syntax tree, so a product macro that expands to it and `[[nodiscard]]` count, and so does one inherited from an earlier declaration of the same unit. A header is any file of the unit but its source. With the attribute, `-Wunused-result` under the sealed `-Werror` refuses a call whose result is ignored, in tests too. Fields: `module`, `file`, `line`, `name`; one finding for one declaration, however many units and modules include it, under the module whose package holds the header, else the first that includes it. Not judged: a function declared only in a `.c` file, a declaration written by a macro of the gate, the generated glue header of an event module, the headers of the gate, the system and vendored libraries. An attribute on the returned type (`enum [[nodiscard]] status`) does not count: the function has to say it |
| `module-not-in-policy`, `policy-module-without-facts`, `missing-dep-facts` | facts and policy disagree, or a dependency has no facts. A missing file is a finding, never a pass. A folder of `[global] house_rules` that holds no measured file is a `policy-module-without-facts` too, so a folder that moves cannot leave the rules unseen. A folder of which only a header was seen through another package counts as not measured; a folder with only headers that its own package measures counts as measured. (Only a dependency of the gate's cell is gate-owned and exempt: `gate//...`, #324; a product's `//ctest:x` or `//third_party/...` needs facts.) |
| `multiple-side-effects`, `side-effect-in-condition` | error: a full expression in a graded target (not `c_test`/`c_fuzz`) that modifies more than once or modifies in a conditional place. A side-effect operator is an assignment (`=`), a compound assignment (`+=`, ...), `++` or `--`. A full expression is an expression that is not part of a bigger one: an expression statement, an `if`/`while`/`do`/`for` condition, the first or third clause of a `for`, a declarator's initialiser (each declarator of `int a = i++, b = j++;` is its own), a `return` value; the statements of a GNU statement expression are full expressions of their own. `multiple-side-effects`: more than one operator in one full expression (`a[j] = i++`, `x = y = 0`, `i++, j++`). `side-effect-in-condition`: an operator in an `if`/`while`/`do`/`for` condition, in an argument of a call, or in an operand of `&&`, `\|\|` or `?:` (`if ((n = read_next(p)) > 0)`, `f(i++)`, `ok && (n = 1)`). A single operator as an expression statement or in the first or third clause of a `for` is fine (`n = read_next(p);`, `for (i = 0; i < n; i++)`). Fields: module, file, line (of the full expression). One finding per module, file, line and rule; a line written in a header is charged to every graded module whose unit read it. The scanner records `side_effects` per function; facts without the key mean none recorded. Not shown: a side effect inside a called function is not counted, so `f() + g()` with interacting calls still compiles; `a[i] = i++` is refused earlier by the sealed `-Wunsequenced` under `-Werror`. Tests: `test_structure_effects`, `test_structure_scan_effects`; canaries `side-effect-multiple`, `side-effect-condition`, control `side-effect-green`; selftest cases `sidemulti`, `sidecond`, `sideok` in `selftest/structure.sh`. |
| `no-status-type` | info (#77): the policy names no `status_type`, so `return-convention` judged nothing. `functions` is the number of findings it would give, apart from a struct that holds a status behind another member, which cannot be told without the name. Without this line there is nothing of the other kinds to refuse |
| `page-rest-stated` | info: a call of `first_page_only`, by which the code says that it leaves out the rest of a list on purpose. One finding for each use, also where `page-total-unread` would report nothing. Section 2b. Fields: `module`, `file`, `line`, `name` |
| `page-total-unread` | info: the code asks for one page of a list and never looks at the total. Section 2b. Fields: `module`, `file`, `line` (the call that gets the page), `name` (`variable.member`) |
| `plain-char-arithmetic` | error: plain `char` holds text and may be passed to functions, but may not be an operand of arithmetic (`+ - * / % & \| ^`, unary `- + ~`, `++`, `--`, compound assignment), a relational comparison (`< > <= >=`), a shift or an array index, and may not be converted to a wider integer type (`short`, `int`, `long` and their unsigned forms, implicit or explicit). Bytes and UTF-8 code units are `uint8_t`; the same code then behaves alike where `char` is signed (x86-64) and unsigned (aarch64), for every byte at or above 0x80 (SEI CERT STR34-C, PORT-02). The type is the computed one after typedef expansion, so `typedef char text_t` is still plain `char`; `signed char`, `unsigned char` and `uint8_t` are not. Allowed: `==` and `!=` against an ASCII constant (below 0x80) or against another plain `char`; a plain `char` passed as a call argument (the callee owns the conversion; `isalpha(c)` should still be written `isalpha((unsigned char)c)`); a cast to `unsigned char` or `signed char` (not wider), which is the way to read a text byte as a number; assignment of an `int` to a `char`. The scanner records `plain_chars` per function (`file`, `line`, `context` one of `arithmetic`, `comparison`, `shift`, `index`, `conversion`); one finding per module, file and line, charged to every graded module that read a header. Facts without the key mean none recorded. Not shown: text passed to vendored libraries as `char *` is out of scope; a `char` that reaches an operator only through a `switch` or a `char`-returning function value is a `conversion` only where clang widens it; the bare `s[i] >= 0x80` on a `const char *` is already refused on x86-64 by `-Wtautological-constant-out-of-range-compare` under `-Werror`, so the rule is what catches it where the compiler does not (aarch64, widened first). The `-funsigned-char` test run named in the issue as the dynamic counterpart is not part of this change. Tests: `test_structure_chars`, `test_structure_scan_chars`; canaries `plain-char-compare`, control `plain-char-green`; selftest cases `charbad`, `charok` in `selftest/structure.sh`. |
| `plain-integer-type` | T047 (PORT-01): a struct or union member, a file-scope object, a parameter or the return type of an external function is spelled with plain `int`, `long`, `short`, `signed` or `unsigned` (`long long`, `unsigned int`, ... included), also through a typedef the product itself wrote (`typedef int count_t;` does not launder it), as `_Atomic(int)`, or as the return type of a function declared through the product's own function typedef (`typedef long getter_t(void); getter_t count;`). Fixed-width types, `size_t`, `bool`, `char`, enums, aggregates, floating types and pointers pass; locals and `static` functions' signatures are not checked; `main` keeps its C17 signature. Pointers pass whatever they point to (`const int *values` is not read; the issue allows pointers). `typeof` is not resolved: it is a guarded extension (`guarded-feature`, docs/product-checks.md). Limit: the return type of a definition after a prototype is recorded as the prototype spelled it, so `int f(void) {...}` after `int32_t f(void);` is not reported (callers see the prototype; where `int32_t` is not `int` the two conflict and the build fails), and a header's `int f(void);` read after such a prototype in the same unit is reported only by units that read the header first. Fields: module, file, line, name, `where` (`member`, `object`, `param`, `return`), `type` |
| `platform-asserts-missing` | T047: a graded `c_binary` whose closure (itself and its dependencies, transitively) never read `rt/platform.h` from the gate's own header tree. The header is part of `gate//rt:require` (list it in `deps`, `#include "rt/platform.h"`): `_Static_assert`s on `CHAR_BIT == 8`, two's complement, `sizeof(size_t)` (4 or 8, the width of a pointer), `int` at least 32 bits. Reading the header is not compiling it: a product that defines its include guard `RIGOR_RT_PLATFORM_H` first skips every assert and still reads the file, so that `#define` (of any gate header's guard) is `reserved-macro` of `semantic-suppressions` (#320, docs/product-checks.md) |
| `pointer-cast` | error: an explicit cast the language subset forbids, outside the one module the policy names `cast_module` (`[global] cast_module = "//core:core"`; no key, no module may cast). Fields: module, file, line, `cast` (the class), `source` and `target` type. Classes: `byte-to-object` (a `void *` or byte pointer, `char`, `signed char`, `unsigned char` and typedefs of them, cast to a pointer to a non-byte object type: the struct overlay of input bytes), `unrelated-object` (one object type to another), `function-pointer` (a function pointer to another function type or to an object pointer, or back), `pointer-to-integer`, `integer-to-pointer` (a null pointer constant is not one), `unknown-pointer` (types the scanner cannot read: never a pass). Allowed anywhere: a cast to `void *` or to a byte pointer, qualifier-only casts, and the implicit `void *` to `T *` conversion of an assignment or initialiser (the generic-context pattern: not checked, so a wrong context pointer still compiles). The scanner records explicit casts (`CStyleCastExpr` whose clang cast kind is `BitCast`, `IntegralToPointer` or `PointerToIntegral`) as `pointer_casts` per function and per unit, with the types after typedef expansion; facts without the key record none. A cast written in a header is charged to every graded module that read it. `-Wcast-align` and `-Wcast-function-type` are the compiler backstop (rules/c.bzl); `-Wcast-function-type` already refuses a direct function-to-function cast at compile time, so a function pointer can only reach this rule through `void *` or an integer. Unions are the next two rules. Tests: `test_structure_casts`, `test_structure_scan_casts`; canaries `pointer-cast-overlay`, `pointer-cast-function`, control `pointer-cast-green`; selftest cases `ptrcast`, `ptrcast_ok` in `selftest/structure.sh`. |
| `raw-contract-call` | error: in a `c_event_module`, a use of its event contract that the contract does not allow, in any file of its units but the contract's, the toolchain's, the gate's and the generated glue header. Fields: module, file, line, `use` (`arithmetic`, `array`, `call`, `cast`, `field`, `global`, `indirection`, `literal`, `member`, `object`, `offset`, `redeclaration`, `reference`, `size`, `type`, `typeof`, `union`) and `name`. The scanner writes the uses as `contract_uses` per unit, only for a module whose `CSources` name contract headers (`--contract`, with `--glue` for the glue header); what each `use` is, and the allow list: docs/events.md, "What an author may use of the contract (G4d)". Tests: the scan cases `contract-uses`, `contract-uses-glue`, the judge cases `struct-contract-uses`, `struct-contract-use-kind`, and `selftest/event_module.sh`. |
| `recursion` | a cycle in the direct call graph of the whole product (all modules, all translation units): self-recursion, mutual recursion across files and across modules. Names the cycle. A callee the product does not define (libc, a dependency's export) is a leaf. Two programs (`c_binary`) may define the same names; each program has its own nodes, a library function is shared. |
| `reserved-identifier`, `identifier-collision` | error: a name the product declares that the C library reserves, and external names the linker may merge. Both are decided over the declarations of a graded target (not `c_test`/`c_fuzz`); the facts are `names` per unit: every named declaration made by the product's own text (not the toolchain's headers, not a gate-owned library, not an implicit declaration) with `kind` (`function`, `object` (variables and parameters), `type` (typedef), `tag` (struct, union, enum), `enumerator`, `member`), `scope` (`file`, `block`, `member`) `defined` (a function with a body, an object that is not a bare `extern` declaration) and `linkage` (`external`, `internal`, `none`: a `static` function or object is internal, a function or object at file scope otherwise external, a block-scope `extern` external). `reserved-identifier` (C17 7.1.3, 7.31, SEI CERT DCL37-C, UB-08): a name `__x` or `_X` (underscore and a capital) of any kind and scope, members and parameters included; a name `_x` (underscore and a lowercase letter) at file scope or with external linkage; and, for an external function or object the product defines (a prototype of a library function, such as `char *strdup(const char *);`, is only a declaration), a name of the library's reserved future directions: `str`, `mem`, `is` or `to` followed by a lowercase letter, `E` followed by a digit or a capital letter. Tags and typedefs named `str...` are fine: only external functions and objects are matched against the future directions. `identifier-collision` (C17 5.2.4.1, 6.4.2.1): two distinct external functions or objects whose names are equal in their first 31 characters when case is ignored (`util_strip_tag` and `util_Strip_tag`, or two names that differ only after the 31st character); every graded module of the product is compared together. Fields: module, file, line, name (and `clashes`, the smallest other name, for a collision). One finding per module, name and rule, at the first place the name is declared; a declaration written in a header is charged to every graded module whose unit read it. Not to be confused with `reserved-identifier` of `semantic-suppressions`, which is only about the name `rigor_require` (docs/require.md). Not shown: uniqueness is checked across one product, not against names a future libc may add outside the reserved patterns; a macro's name is `reserved-macro` (docs/product-checks.md), not this rule. Tests: `test_structure_names`, `test_structure_scan_names`; canaries `reserved-identifier`, `identifier-collision`, control `reserved-identifier-green`; selftest cases `namebad`, `namefuture`, `namecoll`, `nameok` in `selftest/structure.sh`. |
| `return-convention` | error (#77, ERR-02), when the policy names the status type of the product: `[global] status_type = "enum kv_status"`, or the name of its typedef, `"kv_status_t"`. The gate imposes no type of its own; a policy without the key is not judged and the result says `no-status-type`; a value that is not `enum` and one name, or one name that is no C type word, is a policy error (exit 2). Judged: a function that is not `static`, declared in a header of a graded target (not `c_test`/`c_fuzz`), a module's internal header included. It may return `void`, the status, a struct whose first member is the status, a `bool` when its name holds `is_`, `has_` or `can_` at its start or after an underscore, with something behind it (`is_empty`, `queue_is_empty`), or a value: another enum, a struct without the status, a pointer, a floating type, an unsigned integer, or a signed integer through a typedef (`int32_t`, `ptrdiff_t`). `why` says what is refused: `plain-signed-integer` (the declaration spells plain `char`, `short`, `int`, `long`, `long long` or `signed char`; `plain-integer-type` refuses most of these as well), `bool-without-predicate-name`, `status-not-first` (the status, spelled as the policy spells it, is a later member of the returned struct), and `returns-negative` (a signed integer through a typedef, and a `return` of the definition holds a negative literal, also behind a macro, a cast, parentheses or either result of `?:`; `line` is the first such `return`). One finding for one declaration, under the module whose package holds the file. Fields: `module`, `file`, `line`, `name`, `type`, `why`. Not seen: whether a value is the right one; an error code in another enum, in an unsigned or positive value, in a variable (`int32_t result = -1; return result;`), an enumerator or a computed value; `NULL` as a signal (a lookup returns it for "not there", and the two cannot be told apart); a status inside a named struct member, or spelled in the struct by its other name (the tag when the policy has the typedef); a predicate's name on a function that does something; `static` functions, those declared only in a `.c` file, the generated glue of an event module, a declaration written by a macro of the gate, function pointers, and the functions that a generated library defines (the decoder of a `c_enum`), which are the text of the gate. A function whose negative literal is a value (the -1 of a comparison) is refused too: return an enum, `enum order { BELOW = -1, SAME, ABOVE }` |
| `returned-stack-address` | error (#857, MEM-06, UB-04): a `return`, or a store outside the function's own frame, of the result of a call that points into an automatic object (`return first(local)`, where `first` returns its parameter). Fields as for `kept-stack-address`, without `parameter`. Tests and fuzz targets are judged too |
| `short-name` | error (opt-in via `[global] house_rules`): a declared identifier of fewer than 3 bytes (3 ASCII characters; multi-byte UTF-8 letters count as their bytes) in `names[]` (functions, objects, parameters, typedefs, tags, enumerators, members), a parameter inside a function-pointer type, function typedef, or function-pointer parameter, or a `goto` label recorded in `house_facts`, except a parameter whose name matches a header declaration of the same function at the same position in another Buck package (comparing the package from `--label`, not a sub-folder of the same package). Short names obscure meaning. Fields: `module`, `file`, `line`, `name`, `kind`. Not seen: headers that no source includes. Counted baseline by `module` and `file`. |
| `split-function-body` | the body is not within one file (an `#include` inside the body) |
| `stale-callback` | error (#263): a `callbacks` entry of a module that no call of the module uses. Fields: `module`, `callback` |
| `test-real-clock`, `test-sleep` | error (#278): test code reads a real clock (`clock_gettime`, `gettimeofday`, `time`, `clock`, `timespec_get`, `ftime`, `times`, `getrusage`, `__builtin_readcyclecounter`, `__builtin_ia32_rdtsc`, `__builtin_ia32_rdtscp`, `__rdtsc`, `__rdtscp`) or waits a fixed time (`sleep`, `usleep`, `nanosleep`, `clock_nanosleep`, `thrd_sleep`), as a direct call (including through a macro) or with its address taken. Test code is every file of a `c_test` or `c_fuzz` target that no graded module reads, and every file under `tests/`, `test/` or `selftest/` or named `*_test.*`, `*-test.*`, `test_*.*`, `*.test.*` or `*.spec.*` (including in a `c_library` of test helpers). Product code is not judged. External C library function keys count, and `static:` keys for `__rdtsc`, `_rdtsc` or `__rdtscp` count when the key's file is not a file of the product or the unit: a `static` function, member or parameter named `time` or `sleep` is free, and `#include <time.h>` without a use is quiet. Fields: `module`, `file`, `line`, `function`; one finding per `(file, line, function, rule)` under the first module by label. Uses existing facts with no schema change: `calls[]` (with `line` kept from the existing JSON fact) and `refs[]` (in functions and at file scope). Not seen: a helper of the product that reads the real clock and is linked into a test; an indirect call; a wait hidden in a time limit (`poll`, `select`, `pthread_cond_timedwait`); a second call to the same function in the same function body (the scanner deduplicates `calls[]` per `(to, fp_args)` at the first line); a separate call-site file for `calls[]` (uses `func->file`, the expansion file of the function definition). A clock reached through `__asm__("name")`, `syscall()` or inline assembler is not seen. `epoll_wait`, `sem_timedwait` and `sigtimedwait` are not named. A listed place can grow without a word when a repeated call is added. When a run leaves out the library that owns a product file, that file counts as part of the test. `clock_getres` is allowed on purpose, because it reads no time. Counted baseline by `module` and `file`. |
| `typedef-without-tag` | error (opt-in via `[global] house_rules`): a `struct`/`union` typedef without a tag (`why` = `untagged`), an unnamed `struct`/`union` typedef that declares only a pointer or an array (`why` = `pointer-or-array`), an array typedef (`why` = `array-typedef`), or a `typeof`/`__typeof__`/`typeof_unqual` typedef of an unnamed `struct`, `union`, `enum`, or array. Enum typedefs and function/array pointer typedefs (`typedef int (*p)[4];`) are allowed. The gate's type scanner types function pointers through tags and cannot read unnamed aggregates or array typedefs. Fields: `module`, `file`, `line`, `name`, `why`. Not seen: headers that no source includes. Collected when `structure_scan unit` receives `--house-rules yes`. Counted baseline by `module` and `file`. |
| `unchecked-narrowing-cast` | error: an explicit cast that can lose a value, or a mask that stands for one (`uint16_t n = len & UINT16_MAX;`, `cast` = `masked`; docs/conv.md, "A mask in place of a cast"), in the text of a graded target (not `c_test`/`c_fuzz`). There is no exemption to declare: a product converts through the gate-owned checked helpers of `gate//rt:conv` (`rt/conv.h`, docs/conv.md: `if (conv_size_to_u16(len, &n) != CONV_OK)`, each returns `CONV_RANGE` when the value does not fit) and decodes an integer into an enum through a `c_enum` decoder (a generated switch that rejects unknown values). The casts inside the helpers are not the product's by a computed fact: the scanner drops a cast whose file the compiler read from the gate's own tree (another cell than the product's, or the header tree of `rt:conv`, `rt:require` or `ctest` named by `--gate-marker` when the gate is the root cell), the same fact `cscan`'s `gate` flag uses (T131), from the one walk of #317 (the action's real output root `buck-out/<version>`; the scanner has no copy of it); a product's own `rt/conv.h` is the product's, so are a product package `//rt:conv` (the label is bound to the gate's cell, and compared exactly) and a product path with a `buck-out` segment (refused at tree assembly). Fields: module, file, line, `cast` (the class), `source` and `target` type. Classes: `narrowing` (an integer cast to a narrower integer type), `float-to-int`, `to-enum` (an integer, or a value of another enum type, cast to an enum type), `to-bool` (a cast to `bool` of anything but the constants 0 and 1), `unknown-int` (types the scanner cannot read: never a pass). An integer constant written in the source that fits the target is not a fact; widening casts are not either, nor a cast of an enum to its own type (clang's cast kind `NoOp`). The scanner records explicit casts (`CStyleCastExpr` whose clang cast kind is `IntegralCast`, `FloatingToIntegral`, `IntegralToBoolean` or `FloatingToBoolean`) as `int_casts` per function and per unit, with the types after typedef expansion; facts without the key record none. A cast written in a header is charged to every graded module that read it. Implicit narrowing is already a compile error under `-Wconversion`; this rule closes the explicit escape hatch and does not judge how the helper's error is handled. Tests: `test_structure_intcasts`, `test_structure_scan_intcasts` (with `test_structure_intcast_asts` and `test_structure_conv_asts`, real clang ASTs), `test_structure_conv_origin` (with `test_structure_conv_origin_asts`: a product path with a `buck-out` segment, a product `//rt:conv` header tree, an enum-to-enum cast), `test_conv`, `test_enum2c`; canaries `narrowing-cast-u16`, `narrowing-cast-enum`, `rt-conv-buck-out-spoof`, `rt-conv-spoof`, controls `narrowing-cast-green` and `enum-decoder-green`; selftest case `T069` in `selftest/structure.sh` (`narrowconv` reads `rt/conv.h` from the gate's tree). |
| `undecided-stack-address` | info (#857): calls that hand the address of an automatic object to a place the gate cannot judge, one finding per module, callee and parameter with their `count` and the first of them. `why` says which: the product does not define the callee, a call through a pointer that no function is known to answer, a variable argument, or a store whose place the gate cannot tell. `parameter` is 0 for the last |
| `union-not-allowed`, `untagged-union` | error: a union definition (`union { ... }`, a named union, a typedef of one) in a graded target (not `c_test`/`c_fuzz`). `union-not-allowed`: the module is not listed in `[global] allow_unions = ["//core:core", ...]` (listed modules only; the key may be absent: no module may declare a union). `untagged-union`: the module is listed, but the union is not a member of a struct whose immediately preceding member has an enum type (`struct msg { enum kind k; union { ... } v; }`, an anonymous union member or a typedef of the enum included); a union defined on its own, or with another member between the tag and the union, is untagged. Fields: module, file, line. The scanner records every complete union definition as `unions` per function and per unit, with `tagged` decided from the enclosing struct's member order (the AST shape, nothing about names); facts without the key record none. A union written in a header is charged to every graded module that read it. UB-16, UB-11, UB-05: reading a member of an object written through another, and overlapping assignment between members, are confined to the few reviewed modules. Not shown: inside an allowed module, reading the member that matches the tag is not proved (the sound value analysis and tests cover that). Tests: `test_structure_unions`, `test_structure_scan_unions`; canaries `union-not-allowed`, `union-untagged`, control `union-tagged-green`; selftest cases `unionbad`, `unionloose`, `uniontag` in `selftest/structure.sh`. |
| `variadic-definition` | error: a function defined in a graded target (not `c_test`/`c_fuzz`) whose type has an ellipsis, `int f(const char *fmt, ...)`. UB-25: `va_arg` with a wrong type or an exhausted list is undefined behaviour no compiler diagnoses. Fields: module, function, file, line, type. A definition whose type fact is absent is not decided here; the `semantic-suppressions` gate still reports its `va_*` builtins (`forbidden-builtin`). |

Metadata: the limits, modules with their function count, the number of call edges, **every indirect call site** per
function (`file:line pointer` or `file:line callback:<callee>`), and the address-taken functions.

In `rigor grade` the size limits (`function-length`, `statement-count`, `parameter-count`, `nesting-depth`,
`cyclomatic-complexity` keyed by module and function, `file-length` and `line-length` by module and file, and `magic-literal`,
`missing-warn-unused-result`, `discarded-result`, `kept-stack-address`, `returned-stack-address`, `return-convention`, `test-real-clock`, `test-sleep`, `comment`, `macro-in-source`, `short-name` and `typedef-without-tag` counted by module and file) can be baselined per product in `products/<p>/baselines/structure.toml` with their measured `value`: a finding listed in a
human-signed version, and no larger than its recorded value, becomes info `baselined`; a fixed one is `stale-baseline`;
the list and the values only shrink ([baselines.md](baselines.md), #35). `recursion` and the other rules cannot.

### 2a. Where the address of an automatic object goes (#857)
`stack-address-escape` (check 64, [product-checks.md](product-checks.md)) looks at one function body. The structure judge joins the
`pointer_moves` and `pointer_calls` of every module, tests and fuzz targets included, and works out for each function which of its
parameters are kept, which are stored in the object of another parameter, and which its result may point into. It repeats this over all functions until nothing
changes, so the order of the calls, and a recursion (an error of its own), do not matter.
* A call through a pointer takes every function whose address is taken and whose type the pointer can have, as `indirect-cycle-possible` does.
* A callee without facts keeps nothing when it is a `__builtin_` or in the gate's pure set (`memcpy`, `strlen`, ...; the result of `memcpy`, `memmove`, `memset`,
  `memchr`, `strchr`, `strrchr`, `strstr` and `strpbrk` points into the first argument). It keeps every pointer when a library's `REGISTRATION_CALLS`
  lists it. Otherwise it is undecided.
* `list_add(&list, &node)` stores one parameter in the object of the other. It is fine when both objects are automatic and the
  list is declared in the same block as the node or further in, a finding when the list is static or came from the caller, and undecided when it is declared
  further out in the same function.
* A store in memory that is only *reached* through a parameter (`list->tail->next = node`, or a block that an arena handed out) is undecided, not a finding: nothing
  says how long that memory is used.
* Copies in the function are followed without regard to order: a pointer that ever held the address of a local counts as holding it. Fields of a local record are told apart
  one level deep; the elements of an array, the members of a union and what lies deeper are one place. An object whose address is kept and put back before the function returns
  (`old = ctx->sink; ctx->sink = &mine; ...; ctx->sink = old`, with the store in a callee) is a finding.

Measured on 28 December 2026 on `lib/` of [Simple](https://github.com/SimpleSoftwareOrg/Simple), each file scanned alone and all of them judged together: 1,956 source files
and 3,203 test and fuzz files, 288,527 recorded calls. The source files have no finding. The tests have 130, in 94 functions: a test hands a local to a function that stores it in an object of
static storage, which still points at the local when the test has returned (five of them read by hand, all five do). Undecided are 5,409 calls, in 245 findings; 215 of those are callees that
no scanned file defines (`strtol`, the test runner). On the gate's own C, which it does not grade, four of six findings were such pointers left behind and two
were an address put back before the return.

What it does not show: a pointer copied as bytes (`memcpy` of a record that holds one) or hidden in an integer; a pointer that the callee reads out of an object
it is handed (`box_keep(&box)` with `kept = box->data`); what happens later to an object of the caller in which a callee stored the address (`box_set(&box, buf); return box;`);
the variable that a `cleanup` function is handed. A plain store or `return` of `&x`, without a call, is
`stack-address-escape`. Canaries `kept-stack-address`, `kept-stack-address-relay`, `returned-stack-address`, controls `stack-address-read` and `kept-stack-address-static`.

### 2b. A page whose total nobody looks at (`page-total-unread`)

A list with a fixed room ends without a word when it has more entries than the room: the reader takes the first forty for all of them.
A common form of this names the total itself and forgets it:

```c
contracts_finding items[ROOM];
contracts_found found = {.items = items, .cap = ROOM};
size_t shown = contracts_list(world, &found);      /* found.matched is never read */
```

The rule reports a local variable of a page type when all of these hold:

- **The type is a page.** A struct of the product with an integer room named `cap`, `capacity`, `room` or `limit` and an integer total named `matched` or
  `total`. The rows may be a pointer in it or go to the call separately; a struct with a pointer to text, bytes or `const` rows is no page.
- **The room is fixed**: made of literals, enumerators, `const` numbers and `sizeof`, and larger than 1. A room of 0 only counts and a room of 1 wants one row.
- **A call gets the address of the page**, so that it can fill it. `&(page){...}` in the call itself counts too.
- **Nothing in the function looks at the total.** Any use of the member looks at it, and so does every use of the page that hands it on: a copy,
  a `return`, a call that takes it as a pointer to `const`, a pointer kept in a variable. A value dropped by a cast to `void` and a `sizeof` are no use.
- **It is one page, not a walk through all of them.** A call in a loop, with another number of the page (`skip`) that is no constant or is changed, asks for the
  next page each time and is quiet. A loop that asks for the first page of many lists is reported.

Both rules are information: they count and fail nothing. `tools/debt.sh --info page-total-unread --info page-rest-stated` lists them.

**To repair**: compare the total with the room and say how many are missing, or ask for the next page. When the first page is all that is
wanted, say so in the code:

```c
#include "rt/first_page.h"      /* BUCK: deps = ["gate//rt:conv"] */

first_page_only(found.matched);
```

It does nothing at run time. The scanner knows the function by the file it was read from, so a product's own `first_page_only` is not it, and
each use is a finding `page-rest-stated`, whatever its argument. **Any report can be silenced with this one line**, so the count is the guard: a number
that grows is a question for a reader, and `page-rest-stated` stays a finding when `page-total-unread` becomes an error.

What it does not see:

- a list without a total in its page (only the number of rows written), a list asked for with separate arguments (`list(rows, ROOM)`), a loop that
  stops at a limit, a walk through the pages that ends too early, and a page type with other names for the room or the total;
- a page inside another struct, one reached through a pointer or a parameter and one whose room comes from a parameter;
- a total that is read and not acted on: `if (found.matched == 0)` looks at it, and so do `size_t total = found.matched; (void)total;` and a call that takes it;
- whether the room holds the whole list, or whether another function shows the total: both are false reports;
- a function that asks twice with one page and looks at the total of one of the two.

### 2c. A count and the room of its list (`count-past-room`, `count-not-shown`)

A function gets a list and its room, writes what fits and gives back a number. Whether that number is what it wrote or what there is, the call does not say:

```c
struct entry entries[ROOM];
size_t count = list(world, entries, ROOM);
for (size_t i = 0; i < count; i++) { show(&entries[i]); }      /* reads past the room when list() counts on */
```

A loop is judged when a call with an integer result gets a list (a writable array or pointer, not to text, bytes or `void`) followed by an integer, its room;
the condition of the loop uses a value that comes from that result; and the loop reads the same list with `[]` or pointer `+`. It is quiet only when the code
shows that the value stays within the room. That is one of these:

- **at the read**: the condition of the loop, or of an `if` around the read or before it that leaves, compares the index or the count with the room: `i < count && i < ROOM`,
  `if (count > ROOM) return`, `if (count > ROOM) count = ROOM;`, `count < ROOM ? count : ROOM`, `count % ROOM`. The room is the expression that the call got, unchanged since, or a
  constant that is not larger than a constant room (or, for a fixed-size array whose room was replaced or may have changed, not larger than the array's first dimension).
  A room is treated as unchanging only in two forms: a direct name of an integer variable with static storage whose own type is `const` and not `volatile`
  (`static const size_t s_cap`, `extern const size_t g_cap`), or a non-`volatile` integer member reached only by `.` from a variable with static storage whose own type is a
  `const`, not `volatile` struct (no subscript, `->`, `*`, or pointer on the way). A table or a pointer does not count, and neither does a mutable static or global room:
  copy the room into a local variable before the call (`size_t cap = g_cap;`), or stop the loop at a constant within the fixed array bound (`i < count && i < ROOM`).
  A comparison with something larger does not count, and neither does one that nothing follows from.
  A part of the list is read as well: `first + shown` stays within a count when `shown` is at most `count - first` and `first` at most `count`, and none of the three
  changes in between; `entries[count - 1]` when the count does; `count - 1` after `if (count == 0) return`, and `room - left`.
  A loop up to and with the count (`i <= count`), or down from it (`for (i = count; i > 0; i--)`), that reads `entries[i]` reads one entry past it and is an error; with
  `last = count - 1`, or down from `count - 1`, it is quiet;
- **in the called function**: every `return` gives a value that is compared with its room in this way before it grows (`if (total >= room) return total;`, `for (...; total < room; ...)`).
  A function that hands its room on (`return helper(list, room);`, `least(count, room)`, `total = put(list, room, total, one)`) is followed into the helper, through every
  translation unit, up to 32 calls deep. Every function that the call can reach has to stay within the room. The judge asks each function once for each room, and at
  most 65,536 questions for one loop; past either limit the answer is *not shown*.
  A count that goes up once for each step of one `for` over the room is within it too (`for (i = 0; i < count; i++) if (keep(i)) items[kept++] = items[i];`), so
  `count = compact(items, count)` stays within what the list had. A negative number for an error is within the room as long as nothing makes an unsigned number of it:
  compare it first (`if (found < 0) return`), or keep the loop signed; an unsigned comparison such as `(unsigned)found >= 0`, `(size_t)found >= 0`, or `0u <= found` does not prove it is non-negative.

The answer *goes past the room* is `count-past-room`: the function compares its count with the room and counts on after it. Everything else is `count-not-shown`, a function without a
body in the product and a call through a pointer too: **no answer is an error, not silence.**
A run of `tools/debt.sh` over some packages scans the sources of its dependencies that hold the functions asked for (`tools/debt_near.sh`), so its answer about the loops of these packages
is that of a run over all. It says nothing about the loops of other packages: **when a change makes a function count on, a product that judges only the packages it touched does not see the
callers in the others.** A run over all of them does, so a product needs one beside its runs over a part.
That holds for the gate's own limit as well: in a function with so many lists and changes that the search is stopped, the loops that are left are not shown. There is no mark that silences either, and no baseline of a product takes them.

A person repairs it with a comparison, at the read or in the called function, a test with more entries than room, and, where somebody reads the list,
a line that says how many are missing. `rigor_require(count <= ROOM)` of the gate is a comparison too, but it ends the program: it is for simulators and tests.

`metadata.counted_loops` counts the loops (`seen`, `within`, `past`, `not_shown`). A product with such loops for which the rule sees none is red: `count-loop-unread`.
A tree of clang that lacks a part (an assignment without a right side) stops the scan of a function with a loop, and a source that does not scan is red as always.
Targets of the kinds `c_test` and `c_fuzz` are not judged.

What it does not see. These are loops that a person may well write, and nothing is said about them (except the question limit below, which answers *not shown*):

- **another end of the loop**: a pointer that goes up to the end (`end = entries + count; at != end`, `at < end`), a count that goes down while a pointer goes up
  (`while (count-- > 0) { show(at++); }`), and a loop that ends by an `if` in its body or by `goto` (`for (;; i++) { if (i >= count) break; ... }`);
- **another way to the count**: one that comes back through a pointer (`list(entries, ROOM, &count)`), one from a call with the room before the list, one that another function changes
  between the call and the loop (a global, a struct whose pointer it got), and a static or global count that a called function changes between the check and the return;
- **another way to the list**: a read through a second pointer to it, a pointer that is set to another list after the call, `&entries[0]` as the argument, and a second list that is read up to the
  count of the first;
- **a count that is kept in a struct and read by another function** (`view->shown = list(view->items, ROOM)` here, `i < view->shown` there), a count that comes back
  inside a struct, a room that is a member of a struct (including one reached through a pointer that another function changes), and a room that is changed through another name
  (`rooms[0]` through the array, `*ptr`, or a pointer to a local room);
- **the judge's question limit**: 65,536 questions for one loop end the search (the answer is *not shown* and can depend on the order of the rows);
- a list that is handed on together with its count: `print(entries, count)`;
- lists of text, bytes or `void`, and a read outside a loop: `entries[count - 1]`;
- a comparison with a cast to a smaller type (`(uint8_t)i < count`);
- an index that is larger than the counter of the loop (`entries[i + 1]`), a separate index variable that grows inside the loop (`entries[at++]`), steps larger than 1 in the loop, a loop that goes down below 0, an index that is signed and negative, and a list that is smaller than the room that the call was given;
- a function that compares its count with the room and writes past it all the same: the rule looks at the count.

What it reports although the code is right: a read held by `==` alone (`if (i == ROOM) break;`: write `>=`), a count kept in an array or added up in steps larger than 1; a count that is the
difference of two pointers, goes up in a helper (`add(items, &count, room)`) or in a struct that the function got, or is held by a `bool` (`bool full = count >= room;`); two calls that split
the room and add their results (`count = list(items, room / 2); count += list(items + count, room - count);`); a `do { ... count++; } while (count < room);` loop after `if (room == 0) return 0;`
or an `if (cond) { count = least(count, room); } else { count = 0; }` after a call that counts on (both reported as `counts on`); `insert(items, count, ROOM, one)`,
where the integer behind the list is not its room (a comparison against the room of a fixed-size array quiets it); a binary search; a room written in two ways (`ROOM` and `sizeof items / sizeof items[0]`); a function of the system, which has no body here;
a mutable static or global room (including a `const` field inside a mutable struct: copy the room into a local variable before the call, or guard the loop with a constant within the fixed array bound);
a bound in a caller further up. A comparison of the index with the room at the read, `i < count && i < ROOM` (with `ROOM` a constant within a fixed-size array, or an unchanged local room), quiets each of them, and it decides something: the loop can no longer pass the end. Canaries `count-past-room` and `count-not-shown`, control `count-room-kept`.

## 3. Hiding recursion or size: every case is red or impossible
| Trick | Why it does not work | Where tested |
|---|---|---|
| **`#include "x.c"`** | impossible: the real build gives a compile only its own source and the declared headers (`headers` must end `.h`), so it fails with `file not found`; the structure action has the same inputs. `included-non-header` is the second wall | `selftest` step "IMPOSSIBLE" (module `included`); gate test |
| **`#include` inside a function body** (a `.h` full of statements) | the body is `split`; and its statements are counted anyway | red `splitbody` |
| **`#line`** to reset line numbers or rename the file | the dump has the actual buffer name and byte offset next to the presumed ones; only those are used, and lines are recomputed from the file's bytes | red `linehide` (21 lines after `#line 1 "tiny.c"`); scanner test `line` |
| **Callback through a vendored library** (`mbedtls_ssl_set_bio(.., send, ..)` whose `send` calls `mbedtls_ssl_write`) | a function passed to the library that reaches any call into the library is a finding (library rule above); a pointer the scanner cannot name keeps the conservative rule | red `tpcallback`, green `tpgreen` (`selftest/structure.sh`); gate tests `test_structure_vendor` |
| **Callback through libc** (`qsort`, `bsearch`, ...) | a direct call whose arguments include a function or function-pointer value, to code the product does not define, is a call site (`callback:<callee>`) | red `callbackcycle` |
| **Computed goto** `goto *p` | refused by `-Wpedantic` (GNU extension); counted as a decision anyway | the scanner |
| **Delete the facts** | a module or dependency without facts is a finding; a partial file is exit 2 | selftest "fail closed" |
| **Function pointers** | every call through a value is an `indirect` site; every non-callee mention of a function is an address-taken ref; the cycle rule above | red `fpcycle`; gate tests |
| **Macro** around the call (`#define STEP(n) f((n)-1)`) | the AST is after expansion; the call is in it | red `macrorec`; scanner test `macro` |
| **Macro that defines the function** | the body is measured by the macro's text and by the expansion site (the larger), flagged `macro`, and refused | red `macrofn`; scanner test `macro` |
| **Pack a body or file into few long lines** | `statement-count` and `line-length` | red `packed`, `longline` |
| **Recursion split across files/modules** | one graph for the whole product | red `mutual`, `xa`+`xb` |
| **Same name, different `static`** to confuse the graph | static functions are keyed by their file | gate test |
| **Statement expressions** `({ ... })` for calls or nesting | refused by the sealed flags: `-Wpedantic -Werror` makes `-Wgnu-statement-expression` an error, and `#pragma` is refused by `rigor facts`. The scanner counts them anyway (a statement expression is a nested block; its calls are edges) | selftest "IMPOSSIBLE" (`stmtexprrec`, `stmtnest`); scanner test `metrics` |
| **`__asm__("name")` label** or **`alias`** attribute renaming a function | the link name is used as the key, so the renamed call lands on the definition. (Both are also refused by `rigor facts`: `inline-asm`, `forbidden-attribute`) | red `asmrec`, `aliasrec` |
| **`__attribute__((cleanup(f)))`** (a call with no call expression) | the dump has the `CleanupAttr`; the cleanup function is an edge from the enclosing function | red `cleanuprec`; scanner test `hidden` |
| **`constructor`/`destructor`, `weak`, `ifunc`** | no recursion in themselves; refused by `rigor facts` (`forbidden-attribute`) | docs/product-checks.md |
| **`goto`** to flatten nesting or loop | a `goto` is a decision (cyclomatic +1), so a chain of them cannot hide complexity; it cannot create recursion (no call) or lengthen the body | red `gotos` (11 > 10) |

## 4. Known limits (honest list)
* A function pointer kept in a struct and passed to code outside the product is not seen as a callback (only values
  whose own type is a function pointer, and function names, are). The product's own indirect calls are all listed.
  (For a gate-owned vendored library, function names inside a struct initialiser or compound literal argument are
  seen. A vendored library could still keep a pointer the scanner does not see as passed: one the product stores into
  a field of the library's own struct by assignment, or hands over in a struct variable filled elsewhere. That is
  acceptable for this class only: the library is pinned by hash, reviewed and trusted (`semantic-suppressions` does not
  scan it), its documented API takes callbacks as arguments (`mbedtls_ssl_set_bio`, `..._conf_rng`, ...), a struct
  variable's members were named at the place they were filled, which is a reference the product's own address-taken
  rule already lists, and an argument the scanner cannot name is `opaque`, so it falls back.)
* A way back through more than one call through a value, without a start of a thread on the way, is not followed: by type alone almost every function that
  stands in a table comes back to itself in a large product (201 findings in one of 2,600 targets, none of them a real way back that we know of).
* Without a start of a thread, a way back that goes on through a vendored library *and* through a pointer (F hands C to the library, C reaches F through a
  table) is not followed either.
* A function of the system that is called through a pointer (`create = pthread_create; create(.., runs, ..)`) starts no thread for this check.
* A generated source without facts that reads a table of the product, with no declaration of its own in a header that the facts hold.
* `indirect-cycle-possible` is conservative: it knows the type of a pointer, not its value. It has no sanction; a
  module that needs a dispatch table must keep the table's functions from reaching a dispatcher of a compatible type.
* Type punning that C itself calls undefined is not seen: reading a struct of function pointers through a pointer to
  another struct type (`(struct b *)(void *)&a`), a copy loop over `unsigned char *` instead of `memcpy`, and
  `memcpy` called through a pointer. The `void *` cast of a *struct* is not a conversion (it is how every ops table
  with a context pointer is written); the cast of a function pointer or a pointer to one is. A union is a conversion
  only when its members' types differ; reading the member last written is not distinguished.
* Typing is by the scanner's reading of clang's type spelling: a type it cannot canonicalise is unknown (fails closed);
  the qualifier and enum rules above are looser than C, never stricter.
* `sizeof(f(x))` and the unselected branches of `_Generic` contribute edges although they are never run: a
  false positive, never a miss.
* Recursion through `setjmp`/`longjmp`, signals or threads is not a call-graph cycle; those symbols are on the
  `rigor facts` deny list.
* A function defined in a vendored library under `third_party/` is trusted, so a call from it back into the
  product (a registered callback) is covered only through the registering call: the library rule above (T106) or,
  for an `opaque` argument, the `callback:` site.
* Facts are release-mode only (like `rigor facts`); code under `#ifdef __SANITIZE_ADDRESS__` is not seen.
* The scanner trusts clang's JSON dump. A forged `structure.json` is as trustworthy as the build that made it (the
  driver builds it freshly on RE, as for every other fact).
* Memory (#589, #594): the judge parses each structure file in an arena of its own, copies the facts the rules read
  (`native/src/structure_keep.c`), and closes that arena before the next file. A closed arena is fenced: its pages are
  replaced by inaccessible ones, so the memory goes back to the system and a fact the copy missed faults at its first
  read in every build. `structure_keep_test` reads every kept field back after the fence. For a load that succeeds and
  for one that fails, it checks that each file was parsed in a fenced arena and that the load leaves none of them open. Two limits come from the fence, and both are
  exit 2: each fenced block stays one mapping for the life of the process (`vm.max_map_count`, 65,530 by default;
  3,856 on a 3,392-module product), and each file reserves at least 16 MB of address space, which matters only under
  an address-space limit (`ulimit -v`). `native/lib/base/arena.c` includes `<linux/mman.h>` for `MAP_ANONYMOUS`, which the
  sysroot's glibc 2.31 hides under `_POSIX_C_SOURCE 200809L`.
