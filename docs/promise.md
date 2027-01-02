# Promises in plain C: `c_promise` and `PROMISE`

A promise states what a function needs (`requires`) and what it guarantees (`ensures`), written in plain C and run as a
`ctest` property test ([ctest.md](ctest.md)). Promises live in a package named `promises` directly below the module's
package, in C files of their own, never inside the module itself.

## Who may write a promise
Only a task contract with `role = "promise-author"` may change a file under a `promises` directory. Each pattern in its
`allowed` list must name a `promises` directory, in a segment that is not the last, and every changed path must be a
promise path. Another role may not change a promise path, except to remove promise files together with their whole
package, which means the head has no entry of any mode below the package's directory and none at the promises
directory, and is never true for a `promises` directory at the repository root. In the role `promise-author` the grade
judges the changed promises on the witness through `mutants-witness`: each promise's own test must pass on the witness,
must fail when the promised function is left empty, and must fail on every other mutant of that function. Only the
promise's own test decides; the module's own tests are not run for it. The contract refuses with
`promise-strength-unchecked` when the grade does not ask for `mutants-witness` in this role. The suite of a promise file carries
the name of its target, and the test of a promise the name of the function: `CTEST_SUITE("NAME", { "FUNCTION", t_FUNCTION })`. Without
such a test its strength counts as unchecked. Strength is about the function: a mutant that changes a constant in a header changes the
promise's own words with it, so it is counted as outside, and the ordinary `mutants` gate judges it. The `promise-weaker` gate
compares changed promises across the merge base and head; it does not judge their strength.

## The rule
```starlark
c_promise(
    name = "conv_promises",
    srcs = ["conv_promises.c"],
    deps = ["gate//rt:conv"],
)
```

`c_promise` is a thin layer over `c_test`. It takes `name`, `srcs` and `deps`, links `gate//ctest:ctest`, and produces the
same test, results, coverage, facts and structure targets as `c_test`. Both the macro in `rules/c.bzl` and `rigor buckfiles`
refuse a `c_promise` outside a package named `promises` (either `promises` or `.../promises`); `rigor buckfiles` reports
`promise-location`.

In the gate's C judges, `c_promise` counts as a test kind alongside `c_test` and `c_model` (`facts_kind_is_test` in
`native/src/facts.c`, and the lists in `native/src/buckfiles_rules.c`, `native/src/decoupling_uses.c`,
`native/src/semantic_table.c`, `native/src/symbols_kinds.c`, and `native/src/symbols_threads.c`).

## Facts of a promise
A `c_promise` target's facts have kind `c_promise` and a `promise` object: `functions` (the `PROMISE(...)` names in its
sources), `sources` (product-relative paths), `module` (the module that holds them), `proved` (whether `prove = True`),
and `unwind` (the bound, or `null`). `rules/promise.bzl` makes these: for every `c_promise`, also without `prove`, it
preprocesses each source with the same mode's compiler, flags and action as the proof (`-DCTEST_PROMISE_PROVE -E`), and
`promise_details` runs `rigor-scan promise_scan` over that preprocessed prove text with the prover's reader
(`promise_discover_names`). A `c_promise` whose reader finds nothing or refuses the text has no facts: the build of the
facts fails. `promise_module` takes the module from `deps`: exactly one dependency must lie in the package that holds
the `promises` directory, and none or more than one is a configuration error that says which dependency to write.
`proved` and `unwind` come from `prove` and `unwind`. A `c_test` has no `promise` object and a `c_promise` must have
one; the facts reader refuses either mismatch, and the `c_facts` rule refuses a target whose kind and promise metadata
disagree.

`rigor judge promise-targets` reads the `promises` list of `assemble` and the target facts, and gives the selected
promise targets and their modules, sorted. A changed `.c` file selects the promise targets that have it as a source; a
changed `BUCK` file selects the promise targets of its package; any other changed or removed file below a `promises`
directory selects every promise target of the product, because a header or other file there can be included from another
`promises` directory and the facts have no include graph. A promise file that is gone at the head (`blob` is `null`)
selects nothing and is no error: its loss is judged by `promise-dropped`.

## The shape
For a function `f`, include `"ctest/promise.h"` and define:

```c
struct f_given { /* arguments, and the values its pointers point at before the call */ };
struct f_got   { /* the result, and the values its pointers point at after the call */ };

static bool f_requires(const struct f_given *given);
static bool f_ensures(const struct f_given *given, const struct f_got *got);
static void f_run(const struct f_given *given, struct f_got *got);
static void f_draw(ctest_draw_t *draw, struct f_given *given);

PROMISE(f)
```

- `f_requires` and `f_ensures` are pure.
- `f_run` only calls the function.
- `f_draw` stays separate from `f_requires`, `f_run` and `f_ensures` so a later prover can call those three without it.
- `PROMISE(f)` defines `static void t_f(ctest_t *t)` (register `{ "f", t_f }` in `CTEST_SUITE`). It has no trailing semicolon.

For each case of the property ([ctest.md](ctest.md), "Property tests"), `PROMISE(f)` zeroes `given` and `got`, calls `f_draw(draw, &given)`, rejects the
case with `ctest_reject(draw)` when `f_requires(&given)` is false, otherwise calls `f_run(&given, &got)` and checks
`f_ensures(&given, &got)`.

A failing check is shrunk and prints the replay token exactly as every `ctest` property test does. When fewer than a
quarter of the 100 fixed cases meet `f_requires` (outside `--replay`), `ctest_property_promise` fails the test with
`the promise was not tested: only N of 100 cases met requires`.

## Example
For `conv_u64_to_u8` from `rt/conv.h`, which returns `CONV_OK` and writes `*out` when the value fits, or returns
`CONV_RANGE` and leaves `*out` unchanged:

```c
#include "ctest/promise.h"
#include "rt/conv.h"

struct conv_u64_to_u8_given {
    uint64_t value;
    uint8_t before;
};

struct conv_u64_to_u8_got {
    enum conv_status status;
    uint8_t after;
};

static bool conv_u64_to_u8_requires(const struct conv_u64_to_u8_given *given) {
    (void)given;
    return true;
}

static bool conv_u64_to_u8_ensures(const struct conv_u64_to_u8_given *given,
                                   const struct conv_u64_to_u8_got *got) {
    if (given->value <= UINT8_MAX) {
        return got->status == CONV_OK && (uint64_t)got->after == given->value;
    }
    return got->status == CONV_RANGE && got->after == given->before;
}

static void conv_u64_to_u8_run(const struct conv_u64_to_u8_given *given,
                               struct conv_u64_to_u8_got *got) {
    uint8_t out = given->before;
    got->status = conv_u64_to_u8(given->value, &out);
    got->after = out;
}

static void conv_u64_to_u8_draw(ctest_draw_t *draw, struct conv_u64_to_u8_given *given) {
    uint64_t bucket = ctest_draw_below(draw, 4U);
    if (bucket == 0U) {
        given->value = ctest_draw_below(draw, (uint64_t)UINT8_MAX + 1U);
    } else if (bucket == 1U) {
        given->value = (uint64_t)(UINT8_MAX - 8U) + ctest_draw_below(draw, 17U);
    } else if (bucket == 2U) {
        given->value = (uint64_t)UINT8_MAX + 1U + ctest_draw_below(draw, 10000U);
    } else {
        given->value = ctest_draw_below(draw, UINT64_MAX);
    }
    given->before = 0U;
    (void)conv_u64_to_u8(ctest_draw_below(draw, (uint64_t)UINT8_MAX + 1U), &given->before);
}

PROMISE(conv_u64_to_u8)

CTEST_SUITE("conv_promises", { "conv_u64_to_u8", t_conv_u64_to_u8 })
```

`conv_u64_to_u8` has its body in a header, so this promise can be tested but not proved: with `prove = True` it is refused
("One text, one program"), because the proof would be about the copy in the promise. A module with a proof defines its
promised functions in a source.

See `selftest/promise/promises/`, `selftest/promise/utf8/` and `selftest/promise.sh` for the full selftest suite.

## Comparing with a reference
Use a reference when a fast implementation (working on several bytes at a time, skipping branches, or using a lookup table)
must agree with a short, slow implementation that is written to be read.

- Keep the reference as a `static` function in a file of the `promises` package, defined beside the promise in the `.c` file
  (or included there). `c_promise` takes only `name`, `srcs` and `deps` (no `headers` attribute), so defining the `static`
  reference in the promise's `.c` file needs nothing new in `ctest/promise.h` or `rules/c.bzl`.
- In `f_ensures`, compute the reference result from `given` and compare it with `got`. Keep the reference independent of the
  fast code: no shared helpers, tables or bit masks.
- Draw lengths, boundary bytes and alignment offsets that reach the fast path, the tail (last block) and unaligned addresses.
  `selftest/promise/utf8/` holds an 8-byte-at-a-time UTF-8 start-byte counter (`utf8_count_fast`) and a planted last-block
  fault (`utf8_count_fast_buggy`), checked against a byte-by-byte `static` reference in
  `selftest/promise/promises/utf8_promises.c` and `selftest/promise/promises/red_utf8_last_block.c`.
- No product target can link a `c_promise` target: `c_promise` takes no `visibility` attribute and wraps `c_test`
  (`native.cxx_test` with `visibility = grade_visibility()`, private outside a grade), and `rigor buckfiles` lists
  `c_promise` among test targets (`native/src/buckfiles_rules.c`, `native/src/buckfiles_targets.c`), refusing any `deps`,
  `exported_deps` or `runtime` reference to one with `bad-argument` (`why: "test-target"`).
- A reference that shares a mistake with the fast version shows nothing about that mistake. Comparing two functions only
  catches places where they disagree.

## Bounded proof (`prove = True`)
`c_promise` accepts optional `prove = True` and `unwind = N` (default `prove = False`). When enabled, `srcs` must name one C
file and the rule defines two additional release-mode targets patterned after `c_model` ([model.md](model.md)):

| Target | What it is |
|---|---|
| `<name>_proof` | canonical JSON result (`promise-proof/2`) written by `gate//promise:run` for any verdict (`proved`, `violated`, `bounded`, `vacuous`, `refused`); fails when the prover gives no verdict |
| `<name>_proved` | the same file, built only when every promise in the file has verdict `proved`; also an `ExternalRunnerTestInfo` test |

Both proof targets have a sub-target `[texts]`: the promise file and the module's sources as the release build preprocesses
them, with the header maps and flags of each compile command. A grade gives these texts to the prover, so the proof and the
library read one text.

The promise file is unchanged. With `prove = True`, the proof is also given the module's own sources: the sources of the
module named in the promise's `deps` and of every product library that module needs through `deps` and `exported_deps`, each
once, sorted by product-relative path. In a build, each source is preprocessed with its own library's release compile flags
(without `-DCTEST_PROMISE_PROVE`) and given to the proof. In a grade, the sources come from the HEAD tree in the driver's
product archive, and the list comes from the gate's own query of the head, never from a file of the product; the manifest
binds each source's path, the sha256 of its tree file and the sha256 of the preprocessed text that was read. A generated
source or a `.c` source of another cell cannot be proved from the graded tree: no verdict (exit 2) with a reason that names
the target. A library with headers only is fine. The judge refuses a proof whose `sources` are missing, extra, in another
order or have another sha256 than the manifest, and refuses a schema 1 proof when the plan has sources. `prove = False`
stays as it is: only the promise file is preprocessed for its facts.

### One text, one program
A proof stands only for a library that is the same program. The runner reads the promise and the sources with the pinned
clang (`-ast-dump=json`) and refuses a text that the prover and the compiler could read as two programs. A refusal is a
verdict, `refused`, with exit 1: the result names the file, the line, what is wrong and what to write instead, and holds no
promise. The text of a system header is exempt, and a macro of a system header counts where it is used. A line marker does
not make a text one of a header, not even with the path of a real one: the runner reads the same headers with the pinned
compiler, below the pinned sysroot and the folder of the compiler, and only a part with exactly the words that it finds there
is exempt. It also has to stand between two complete declarations. A pragma works on all text after it, so a header that holds
one is exempt only as a whole, from its begin to its end, and only when none of its pragmas is still active there. Everything
else is text of the product and keeps every check. Some rules hold for a header too, because they are about values, sizes and
alignments: those on lists of values, on unions with one member or with bytes at their end, on `_Alignas`, and on `_Atomic`.
Refused are:

| What | Write instead |
|---|---|
| `_Generic` | a function for each type |
| a bit-field | a whole integer member, with masks and shifts |
| `sizeof` or `_Alignof` of an expression other than a name, a member, an element or what a pointer points to | `sizeof` of a type |
| a literal with the prefix `u8`, a character with the prefix `U`, a digraph | the plain form |
| an escape that the two do not read in the same way: an octal number with a digit right after it, `\e`, a universal name or a letter outside ASCII in a character or in a literal with a prefix | `"\1" "1"`, or `\x` and two digits |
| a range `first ... last` in an initialiser or a `case` | one line for each value |
| a variable whose first value reads the variable itself, or a struct taken as a member out of a struct literal | a variable of its own first |
| an expression in which one part may change what another part reads or changes, when C leaves their order open | two statements |
| an enum used as a number where its sign counts: arithmetic, `~`, unary minus, shifts, ordering, also in a compound assignment; a wider, floating or pointer-moving use of it, also through an argument, a result or a member; an enum in the size of an array or in `_Alignas` | a cast of the enum to a fixed integer type of its width, and from there on |
| an enum constant that is not an `int`, or an enum with a type of its own | constants between `INT_MIN` and `INT_MAX` |
| a body of the promised function in the text of the promise, also from a header, `static` or `inline` | the body in a source of the module |
| an attribute in double brackets, `static` in the brackets of a parameter | nothing, or an attribute that the gate allows |
| a function of the C library that is not in the list below, or the address of one that is | a listed function, or a proof of the part that does not need it |
| an object of a system header, or a function whose body or second declaration is in one | the code in the module, under a name of its own |
| a call of a function that is declared without the types of its parameters | a declaration with them, or with `(void)` |
| a pointer turned into a number or a number into a pointer | the pointer, and an index for a place |
| a pointer to const, or a text in quotes, that goes on as a pointer that may write | `const` in the type, or a copy |
| memory that holds a pointer, a `bool`, a gap between members or a type with a strict address, used as another type: through a cast, `void *`, `memcpy`, `memset` or `memcmp` | one type for one memory, and a copy member by member |
| a union that holds one of these, used with two of its members | a struct with a member for each kind of value |
| a list of values that gives one place two values: two members of one union, or the same member or element twice | one value for each place, and one member of each union |
| a list of values that goes on without a name after a value with one (`.name`, `[index]`) | a name for every value after the first name |
| a list of values that leaves out the braces of a struct, a union or an array in it | braces around the values of each one |
| a union with one member, when that is a struct or an array | the member without the union |
| a union with `_Alignas` or a type in it that the gate cannot measure, or whose largest member does not fill it | a largest member as long as a multiple of the strictest alignment |
| a const object that lasts for the whole program and starts with one member of a union, when a larger member is used | the larger member as the start, or a struct |
| `_Atomic`, also in a header that the text includes | the type without it |
| `__func__` and its relatives in code that a proof reaches, or outside of every function; in other code, such as an `assert` there, they may stand | the text in quotes |
| a text with a date or a time in the form of `__DATE__`, `__TIME__` or `__TIMESTAMP__`, in the same places | a value that is handed in, or another form |
| the address of a member of a struct that holds one of these, when the program also moves pointers of the member's type | the address of the struct, or a copy of the member |
| a struct assigned from another assignment, `first = second = value` | one statement for each copy |
| two `_Alignas` for one name | the strictest one |
| `_Alignas` for a pointer, or for a struct or a union that is defined in the same declaration | a type with a name of its own |
| a calculation, a size or an alignment with a type that the gate does not know, such as a complex number | integers, `float`, `double`, enums, structs and pointers |
| one name that two files declare in different ways | one declaration in a header |
| an object that lasts for the whole program, may change, and has a const member at any depth | no `const` on the member, or the whole object const |
| a compound literal outside of every function that may change | a variable with a name, or a const literal |
| a compound literal whose address is kept, in the head of a loop or in a function with `goto` | a variable before the loop or the label |
| `++` and `--` of a floating number | `+= 1.0` |
| a floating value that static data starts with, when it is computed and not finite, or cannot be followed | the number itself |
| a construct that this check does not know | ordinary expressions and statements |

A struct that is assigned from a struct literal which reads the same struct is not refused: in the prover's copy the
literal gets storage of its own, as C says, and the promise is judged on that.

Whether a list gives one place two values, or leaves out braces, is the answer of the pinned compiler, which has a warning for
each. The runner asks on a copy of the text in which no pragma can turn a warning off. When a text could be split into other
words there than the runner reads, for example by a comment or a joined line, there is no verdict; the text that `clang -E`
writes has neither.

**Library functions.** The prover brings models of its own for the C library, and a model may allow less than the machine
does. So a proof may use only the functions whose model was compared with the machine, on edge values and with and without
the compiler's own versions: `abs`, `labs`, `llabs`; `strlen`, `strcpy`, `strncpy`, `strcat`, `strncat`, `strchr`, `strrchr`,
`strcmp`, `strncmp`; `memcpy`, `memmove`, `memset`, `memcmp`; `fabs`, `floor`, `ceil`, `trunc` and their `float` forms; and the
built-ins `__builtin_expect`, `__builtin_trap` and `__builtin_{add,sub,mul}_overflow`. The table is `promise/library_rules.c`.
To add a function, add its line there and a file of the same name with edge values to `selftest/promise/library/`;
`selftest/promise.sh` holds both together and runs every value on the machine and through the prover.

**Values that C leaves partly open.** The prover's copy of the text keeps what C fixes and leaves the rest free, so a promise
that needs more than C says is `violated`:
- `memcmp`, `strcmp` and `strncmp` return a number of the right sign and of any size;
- two pointers to different objects are unequal, except when one of them does not lead to a living byte (one past the end), or
  when a text in quotes or a compound literal may share its storage with another object of the same bytes;
- the sign and all other bits of a floating result that is not a number are any, the signalling ones too;
- the size of a copy or a fill stays inside the member that the pointer names, and takes whole objects where a pointer is in them.

**What C leaves undefined with pointers.** The prover gives an answer to some expressions for which C has none, so the copy of
the text asks first, and a promise that needs such an answer is `violated`:
- a call through a pointer needs a function there, also when the pointer comes from a table with only one function in it;
- two pointers are subtracted only inside one object, and only when whole elements lie between them;
- the address of a member or of an element, and a row of a table, needs the whole object there, even when nothing is read. Only
  the address of an element itself may be the one just behind the last of its array;
- an index for an array with a known number of elements stays inside that array, also when the array is a part of a larger object;
- a struct is not copied onto a part of itself.

`_Alignas` with a type means the alignment of that type for both, also on a member.

When the prover can follow a call through a pointer only with an assumption of its own, for example when the pointer is computed
with a side effect, there is no verdict.

The order check asks for each function what it may read and change, through its parameters, static data and pointers, and
repeats this over the calls until nothing changes. A pointer whose target is not known may point to every object whose
address was taken. When the check is not sure, it refuses. The usual case in ordinary code is a call whose arguments are
calls that share a pointer, such as `put(list, make(list))`: name the inner result first. `&&`, `||`, `?:` and the comma
have an order, and are followed in it.

Text that changes with the time of the build does not compile in any mode: `__DATE__`, `__TIME__` and `__TIMESTAMP__`
(`-Wdate-time`). Where a pragma turns that warning off, the form of the text still counts (the table above).

All other names that the preprocessor fills in, such as `__LINE__`, `__FILE__`, `__COUNTER__` and the version of the compiler,
are gone before the prover reads the text: the same command with the same compiler writes that text and builds the library.

In the proof build action, the gate's own `clang` preprocesses the file twice: once with
`-DCTEST_PROMISE_PROVE -E` and once with `-E`. Under `CTEST_PROMISE_PROVE`, `ctest/promise.h` includes the same headers as
test mode (`property.h`, `<stdbool.h>`, `<string.h>`), stubs `CTEST_SUITE(...)` as `_Static_assert(1, "ctest_suite");`, and
expands `PROMISE(f)` to a single marker declaration (`extern const char ctest_promise_marker_f[1];`). The runner checks that:

- Neither file uses any identifier starting with `ctest_prove_`, `ctest_meets_`, or `ctest_cmp_`.
- The two preprocessed token streams are identical outside the exact expansions of `PROMISE(f)` and `CTEST_SUITE(...)`,
  without trusting any `#line` path or flag.
- No function reachable from a runner-generated harness contains an `ASSUME` instruction that the runner did not write
  (including library models such as `abort`, `exit`, `_Exit`, and `longjmp`, or aliases); otherwise the runner exits 2 and
  names the function.
- No function reachable from a runner-generated harness contains an inline assembly statement in CBMC's parse tree
  (`--show-parse-tree`, including empty `asm`), and no non-system text contains `asm`, `__asm`, or `__asm__` (including
  file-scope assembly and `asm` labels in user code). An `asm` label on a declaration inside a system header remains allowed.
- Only `clang diagnostic` pragmas and `#pragma once` (and `_Pragma` expanding to one of those) are allowed;
  every other directive or pragma (other than line markers) exits 2 before CBMC runs.
- Identifiers beginning with `__builtin_`, `__sync_`, `__atomic_`, `__c11_`, or `__CPROVER_` are refused everywhere (and on
  reachable non-harness calls in the goto program) unless listed in the built-in allow-list (`__builtin_offsetof`,
  `__builtin_expect`, `__builtin_add_overflow`, `__builtin_sub_overflow`, `__builtin_mul_overflow`, and
  `__builtin_trap`). `__builtin_unreachable` is refused: CBMC steps over it, a compiler removes the path. Other reserved names (`__x` or `_X`) outside system headers are allowed only for C17 keywords,
  C17 predefined identifiers (`__func__`, `__FILE__`, `__LINE__`, `__DATE__`, `__TIME__`, `__STDC__*`), `_Pragma`,
  `__attribute__`, and the built-in allow-list.
- Outside system headers, `__attribute__` accepts only `always_inline`, `noinline`, `unused`, and `warn_unused_result` (and
  their `__...__` spellings), and `long double` is refused because clang on `x86_64` uses 80-bit extended precision while
  CBMC 6.11.0 uses IEEE 128-bit binary128. `restrict` is refused too: CBMC does not check what it promises the compiler.

The module's preprocessed sources are passed as repeated `--source FILE.i` arguments, each with a `--source-path PATH`
name shown in the result. Each source is its own C17 translation unit in every CBMC call, and every call sees the same
sources: the proof, the function list, the goto program audit, and the parse tree audit. At most 64 source files and 64 MiB
of sources together are accepted; more exits 2. Source paths must be absolute, without `..`, not empty, and not repeated;
otherwise the runner exits 2. A source is read as product text: the guards above apply to it as they do to the promise
text, with system headers exempt. `volatile`, `_Atomic`, `_Thread_local`, `long double`, and `restrict` are also refused in a
source, with the file, line, and construct in the reason. `weak`, `alias`, and `ifunc` are refused. A source that defines
`main`, a name beginning with `ctest_` or `__CPROVER_`, or a function the prover has its own model for is refused. A name
with external linkage defined in two supplied files, function or object, is refused. `abort`, `exit`, `_Exit`, `assert`,
and `malloc` in a source end with no verdict and the reason `the prover cannot follow <name>, called by <function>: a path
that ends there would count as kept`: the prover models some of them with an assumption and others can fail. A reachable
`*.no-body.*` property, a missing body, or a prover warning that changed, replaced, or ignored a definition or a conflicting
declaration is exit 2, never a verdict.

Static data that is not `const` may have any value when the promised function is called: the prover is run with
`--nondet-static` for every proof, also when no source is supplied. A promise about a function with state must hold from
every state; `static const` data keeps its value. The prover leaves an object with a const member, and a compound literal
outside of every function, at the first value as a whole, so the runner refuses both when they may change.

The runner then appends its own two entry functions for each marked promise `f`:

- `ctest_prove_f`: leaves `given` and `got` uninitialized (symbolic), assumes `f_requires(&given)`, runs `f_run(&given, &got)`,
  and asserts `f_ensures(&given, &got)`.
- `ctest_meets_f`: leaves `given` uninitialized, assumes `f_requires(&given)`, and asserts `false` (must fail when
  `f_requires` can be met).

The runner (`gate//promise:run`, in `promise/`, with no product code linked into it) runs the pinned CBMC 6.11.0
(`toolchains//:cbmc`) with `--c17 --arch x86_64 --no-self-loops-to-assumptions --nondet-static --json-ui --trace`, `--unwind N`,
`--unwinding-assertions`, and checks on
bounds, pointers, pointer overflow, signed and unsigned overflow, conversions, division by zero, undefined shifts, and memory
leaks. Time and memory limits live in one place (`promise/limits.h`: 120 s CPU/wall-clock, 2 GiB address space, 64 MiB output).
Both modes require `--cpp PATH` (the pinned `clang-19` from `toolchains//:llvm`): the runner links it as `gcc` inside a
private temporary directory under `$TMPDIR`, which it removes on exit, and runs CBMC with only `PATH` (that directory), `TMPDIR`,
`LC_ALL=C` and the sysroot. `--sysroot DIR` (the pinned `toolchains//:sysroot`) is required: the prover's own models of
`memcpy` and its like include headers, and they must never be those of the host. If the preprocessor fails or produces no output, or if CBMC reports an error or
leaves a reachable non-internal function without a body, the runner exits 2 without writing a result file.

| Verdict | When |
|---|---|
| `proved` | every check in `ctest_prove_f` passed within the unwind bound and `ctest_meets_f` failed its assertion (so `f_requires` can be met) |
| `violated` | a non-unwind check failed (the promise assertion, or a bounds, pointer, overflow, conversion, division-by-zero, shift, or memory-leak check); `given` and `got` record the counterexample |
| `bounded` | no non-unwind check failed, and an unwinding assertion failed |
| `vacuous` | `ctest_prove_f` passed and `ctest_meets_f` succeeded, meaning `f_requires` can never be met |
| `refused` | nothing was proved: the prover and the compiler could read the text as two programs (see "One text, one program") |

`violated` takes precedence over `bounded`, both within a promise and across promises in one file. An unfinished check (on a
passing exit status), timeout, memory-limit failure, signal, unexpected exit status, or output that does not parse produces
no result file and exits 2.

The result is one line of canonical JSON with sorted keys (schema `promise-proof/2`), carrying `bounds` (`arch`, `unwind`),
`limits` (`memory_bytes`, `time_s`), `promises` (sorted by `name`, each with `verdict`, plus `property` for `bounded` and
`given`/`got`/`property` for `violated`), `schema`, `sources` (sorted by `path`, each with `path` and
`preprocessed_sha256`, empty and present when no source is supplied), and the overall `verdict`. A `refused` result has an
empty `promises` and one more key, `refused`, with `file`, `line`, `what` and `instead`.

When preprocessing with `clang-19 -E -std=c17`, CBMC 6.11.0 reads `limits.h`, `stdbool.h`, `stddef.h`, `stdint.h`,
`string.h`, `inttypes.h`, and `float.h` directly without another compiler. It does not parse glibc's `stdio.h`, `stdlib.h`, or
`math.h` from that output because glibc emits `typedef __float128 _Float128;` under clang, which CBMC rejects.

## What a proof costs
The runner accepts `--cost FILE` in proof and compare mode. It writes one line of canonical JSON:
`{"counter":"perf_event_open","instructions":N,"schema":"promise-cost/1"}`. `N` is the user-space instructions retired by
all CBMC processes that call started, added up. When the counter cannot be opened, was time-sliced (multiplexed), or counted
nothing, the line is `{"counter":"unavailable","instructions":null,"schema":"promise-cost/1"}`: never a guess and never 0.
Without `--cost` no counter is opened. A failure of the counter never changes the verdict or the exit code; a file that
cannot be written is exit 2.

The counter is opened for each child's pid by its parent, disabled, with `enable_on_exec` and `inherit`, while a pipe holds
the child before it execs CBMC. The descriptor stays in the parent, so CBMC receives no extra open descriptor. A count moves
by a few instructions from run to run (and through a shell wrapper it includes the wrapper): it is reported only in this
separate file, never inside a proof or compare result. Proof and compare results stay byte for byte what they are, and a
count is never hashed, cached or judged.

The proof mode has no `--function` option, so the cost of `selftest/promise/promises/conv_promises.c`, which holds the two promises of
`selftest/promise/bodies/narrow.c`, is measured for both together at unwind 4. `selftest/promise.sh` prints it: 4,085,885,939
instructions in one run. Repeated runs of an earlier input differed by up to 90,000: the drift that keeps a count out of a result file. The runner's own reading of the text with clang is not in this count.

## Comparing two revisions of a promise (`run --compare`)
The runner (`gate//promise:run`) also supports comparing two preprocessed revisions of a promise file (each produced by
`clang -DCTEST_PROMISE_PROVE -E`):

```text
run --compare OLD.i NEW.i --cbmc PATH --cpp PATH --sysroot DIR --old-unwind N --new-unwind M --out FILE [--arch ARCH] [--function NAME] [--test-input TEST.i] [--check-pair]
```

Compare mode does not accept `--source`; `--compare` with `--source` exits 2. Nothing else in compare mode changes.
With `--function NAME`, only promise `NAME` is compared; without it, every promise discovered in either file is reported.
With `--test-input TEST.i`, the runner also requires the head test text and new proof text to match outside the expansions
of the macros of `ctest/promise.h`, by the same guard that proof mode uses; `--check-pair` stops after that check. The
grade's compare action always passes the head test text, whether the target is proved or only tested.

#### A weaker promise
`requires` and `ensures` say what is promised; `run` and `draw` say what is called and with which inputs it is tested. A
prover cannot compare two of those, so their texts must be the same: the text of `f_run` and of `f_draw`, and of every
function, type, constant and object of the file that they use, after the renaming below and without comments and layout.
Another text is `weakened`, with `failed` `run` or `draw`. The owner may approve that step like any other weakened one.

For each promise `f` present in both files, if `M < N` the verdict is immediately `weakened` with the reason
`new unwind bound is smaller than old unwind bound`, regardless of the predicates. Otherwise, within the **old** unwind
bound `N` and with `got` left free (neither `f_run` nor the module's code is called), the runner checks:

- **A:** for every `given`, `old_requires(given)` implies `new_requires(given)`.
- **B:** for every `given` meeting `old_requires(given)` and every `got`, `new_ensures(given, got)` implies
  `old_ensures(given, got)`.

Both checks run with the same open values as a proof ("One text, one program"): static data that is not `const` begins with
any value, and what C leaves open in a result of the C library, in a number or in an address stays open. Each side gets
values of its own. So a predicate that needs one of them counts as weaker as soon as its words change, also when they only
say the same in another way. Only for such a predicate the words decide too: when `f_requires` and `f_ensures` are the same words,
and so is every declaration that they reach, they promise the same and the two checks cannot make them `weakened`. Every
declaration counts, also one of a system header, with the pragmas that are active at its place; the same words about two
different types are two promises. The text of `run` and `draw` is compared in the same way. The
structs `f_given` and `f_got` do not count there, because their members are compared by name, type and order; they do count when
an alignment, an attribute or the type of a function stands in them or in a type behind them. The words `f_given` and `f_got`
mean these two structs and nothing else: a text that uses one of them for a function, an object, a type, a member or a second
struct is refused, in a proof too. A refused text is `undecided`, whatever its
words or the two checks say. A table of the runner that is full is a failure of
the runner (exit 2), never a shorter check.

Compare mode also passes `--no-self-loops-to-assumptions`, refuses reserved identifiers (`ctest_prove_`, `ctest_meets_`,
`ctest_cmp_`), applies the same pragma, assembly, built-in, reserved-name, attribute, and `long double` allow-lists (using
`promise_sys_compute_shared` to identify headers that are byte-for-byte identical in both files), and audits every harness
and reachable function in the goto program and parse tree for unauthorized `ASSUME` instructions, inline assembly statements,
or disallowed built-in calls (exiting 2 with the function's name).

| Verdict | When |
|---|---|
| `kept` | `new_unwind >= old_unwind`, `given` and `got` match, both predicates are pure, both A and B hold, and `run` and `draw` have the same text, down to the last declaration that they use |
| `weakened` | `new_unwind < old_unwind`, or the words of a predicate changed and A fails (records `failed: "A"` and `given`), or B fails (records `failed: "B"`, `given`, and `got`), or the text of `run` or `draw` is another (records `failed: "run"` or `"draw"`) |
| `undecided` | a text is refused (see "One text, one program"), `given` or `got` members differ in name, canonical type, or order (including enum enumerators/values), a predicate modifies static data, an unwinding assertion or other predicate check fails, or the prover does not finish |
| `new` | `f` appears only in `NEW.i` |
| `removed` | `f` appears only in `OLD.i` |

When a promise present in both files has different preprocessed texts and its verdict is `kept`, the runner compares it
again with `OLD` and `NEW` exchanged and the two unwind bounds exchanged. If that direction is `weakened`, the entry
carries `"stronger": true`; if it is `kept`, `"stronger": false`; if it is `undecided`, or the second comparison faults,
`"stronger": null`. The verdict stays `kept` and the exit code does not change: `stronger` is information, and a fault of
the second comparison never hides or changes the first verdict. When the two preprocessed texts are equal, no second
comparison runs and there is no `stronger` field.

Across promises, the overall verdict is the worst in order `weakened`, `removed`, `undecided`, `new`, `kept`. Verdicts
`kept` and `new` exit 0; `weakened`, `removed`, and `undecided` exit 1; a failure of the runner itself exits 2 without
writing a result file. Output is one line of canonical JSON with sorted keys (schema `promise-compare/1`), carrying
`bounds` (`arch`, `new_unwind`, `old_unwind`), `limits` (`memory_bytes`, `time_s`), `promises`, `schema`, and `verdict`.

### Isolation of `OLD.i` and `NEW.i`
Both preprocessed files are combined into one C17 file by a two-pass token-level alpha-renamer (`promise/rename.c`) that
prefixes user-declared identifiers in `OLD.i` with `_cg_old_` and in `NEW.i` with `_cg_new_`:

- **Macros** are already expanded by `clang -E` before the runner sees either file, so old and new expansions cannot collide.
- **System headers** (entered with line-marker flag `3`, closed by a matching return marker, and found below the pinned
  sysroot or the folder of the pinned compiler) are treated as shared system headers only when their spans are byte-for-byte identical in both `OLD.i` and `NEW.i`; any other text marked with flag `3`
  is renamed on both sides like user code, and a bare marker flag never marks text as a system header. Shared system
  identifiers (such as `size_t`, `uint64_t`, and `memcpy`) are left unrenamed so CBMC's built-in models still apply.
- **Helpers, functions, variables, typedefs, and enum constants** declared in non-system code are renamed with their side's
  prefix, so `NEW.i` can never silently call a helper or read an enum constant or lookup table from `OLD.i`.
- **Struct and union tags** are tracked in a separate tag namespace and renamed with their side's prefix; **member names**,
  member accesses (`.`, `->`), designated initializers, `__builtin_offsetof` members, and `goto` labels keep their original
  spellings.
- **Static data** (both file-scope and function-local) is isolated per revision. Mutable (non-`const`) file-scope static
  variables are identified from CBMC's `--show-symbol-table --json-ui`, snapshotted with `memcpy` around each predicate call,
  and asserted unchanged with `__CPROVER_array_equal` (zero loop unwinding cost). Function-local mutable static variables
  are checked for direct assignments or address-taking in the call graph of each predicate via `--show-goto-functions --json-ui`.
  Any predicate that changes static data makes the verdict `undecided`.

`selftest/promise/compare/` holds the compare fixtures, and `selftest/promise.sh` runs them.

### Running in a grade (design note)
`rigor judge promise-weaker` judges the manifest; the later pieces add the grade step:
1. Assemble records every promise file of both sides with its target labels, bounds, promise names, `old_path` for a moved file, and the head proof result bound by path, prove and test text hashes, and bound.
2. Only when there are promise files, make a base archive; otherwise no base tree, preprocessing, prover or CBMC, and the judge emits one `nothing-to-judge`.
3. In one Buck2 action, unpack both archives under equal relative paths and preprocess with the pinned clang: old and new prove text with `-DCTEST_PROMISE_PROVE -E`, head test text with `-E`; record the sha256 values. The proof itself reads the texts of the release build (`[texts]`), and so does the comparison for the head when they differ from these. Missing files or failed preprocessing emit no result.
4. Run `gate//promise:run` only with the gate's pinned clang, sysroot, CBMC and limits; product code supplies no tool. A code of 2 or more, or a death by signal, fails the action with its status and none of the promise text, so the grade stops with exit 2 and never passes. A killed action or an empty result of a code 0 or 1 run remains missing-result data and also never passes.
5. Before any comparison, refuse a head pair whose test text and proof text differ outside the expansions of the macros of `ctest/promise.h`, for every compared target, proved or not. Compare whenever the preprocessed text differs, or the effective bound differs, whether a side is proved or only tested; a side without a declared bound uses `16` (`PROMISE_COMPARE_UNWIND`). Bind both paths and both text hashes. A head promise only tested after being proved is `promise-weakened` half `prove`; the scope names each side's bound or `none`, keeping an old bound. Check at the end that every merge-base promise is kept, weakened, undecided, not-compared, dropped, or lies in a file with equal texts and bounds, else `promise-not-compared` `not-judged`. A dropped promise scope ends `:dropped`; to move a promise between two files that both remain, remove it in one change with approval for the dropped promise and add it in a later change.
6. The `promise-proved` finding carries `unwind`, the head proof's bound that the judge checked against the manifest and the proof. The verdict lists one `proof-bound` assumption for each proved head promise, named `<path>:<function>` with that bound as `count`; two bounds for one name are refused as an internal error. `rigor verify` checks these entries against the `promise-weaker` gate and `core.inputs.promise_files`.
Without Buck2, action scheduling, archive unpack, worker sandbox, pinned tools, timeouts and cache behaviour are untestable; `selftest/promise.sh` covers the prover and compare.

## What `proved` means and what it does not
`proved` means: for the target the prover was told (`x86_64`, Linux, C17), with the promise file and the module's supplied
sources, for every input `given` that satisfies `f_requires(&given)`, every execution that stays within the loop unwinding
bound `unwind` satisfies `f_ensures(&given, &got)` and triggers none of the enabled CBMC checks (bounds, pointers, pointer
overflow, signed and unsigned overflow, conversions, division by zero, undefined shifts, memory leaks), and at least one
input satisfies `f_requires(&given)`.

It does **not** mean:
- Behavior beyond the bounds. Loops in the module's sources and in the promise are all unwound only up to `unwind`; `unwind`
  covers loops of the module too, not only the promise predicates. Although unwinding assertions fail when a loop can run
  longer, `proved` says nothing about inputs that violate the time, memory, or architecture assumptions.
- Proof of code that was not supplied. Only the promise file and the sources of the module and the product libraries it needs
  through `deps` and `exported_deps` are given to the prover. A generated source or a `.c` source of another cell is refused
  with no verdict; a called function with no body in the supplied sources also gives no verdict, never a proof.
- Completeness or faithfulness of the promise. A trivial `f_ensures` returning `true` or an overly narrow `f_requires` is
  `proved` as long as it is satisfiable.
- Proof for other targets. Widths, signedness, alignment, endianness, and ABI match only the target passed to the prover
  (`x86_64` Linux), not `wasm32` or `aarch64`.
- Soundness outside the enabled checks and C model, or purity of `f_requires` and `f_ensures`. CBMC checks its own model of
  C and its libraries; bugs outside the harness (for example, in code `f_run` never calls) or inside unmodeled external
  functions are not proved absent.
- A function that has no body in any supplied file: the runner exits 2 with its name instead of giving a verdict. A
  module file that was not supplied, or one reached only through another cell, is a missing body, not a proof.
- Static data that is not `const`: its value when the call begins is unspecified, so it is not an initial-state proof.
  Static `const` data keeps its initializer.
- That `f_run` actually calls the function named by the promise; the runner cannot distinguish a `run` body that computes the
  expected output directly from one that calls the target function. A later change of `run` is reported as a weaker promise.
- Meaning that C17 leaves open and the two tools settle differently is refused or left free (see "One text, one program"),
  as far as the gate knows it. The rounding mode is the default one: `-frounding-math` is not in the flags, and a proof cannot
  reach `fesetround`. Products and sums round one after the other in both, because every optimising mode has
  `-ffp-contract=off`.
- Access to an object through a pointer of another type is allowed for plain numbers: the shipped build is compiled with
  `-fno-strict-aliasing`, so the compiler reads memory as bytes, as the prover does. Reads of values never set and functions
  that end without their `return` are refused by the compiler flags of the gate, not by the prover.
- The list of library functions stands on values that were compared, not on a proof of the models. The values come from the C
  library of the machine that runs the self-test.

## What it does not show (property testing)
- Inputs that `f_draw` never produces. With at most 65,536 combinations of its draws all of them run; with more, 100 fixed cases and up to
  2,000 with the constants of the module. A bug in another corner is not seen.
- That `f_requires` or `f_ensures` is complete or faithful to the specification. A trivial `f_ensures` returning `true` passes.
- Formal proof. Passing a property test is sampling, not a proof for all inputs.
- Purity of `f_requires` and `f_ensures`, or that `f_run` only calls `f`. Those are conventions for the prover.

## Objections to promises

An objection is a query, not a gate: it runs one input on the hidden witness and returns one word. It never enters a verdict,
a contract, an approval or a grade, and a confirmed answer is work for a promise author.

### Running it

The gate operator runs it with the hidden witness, the product clone and a gate-owned ledger outside all three trees:

```sh
gate/rigor objection --product-repo R --base B --head H --witness DIR --objection F \
  --product P --ledger L --work W --out A [--task T] [--caller C]
```

`A` holds one word and a newline; the command prints no compiler or witness output. `--base` is a ref or a commit as
for `rigor grade`, and the promise comes from its merge base with the head. `--product` is required as for `rigor grade`,
and its `policy.toml` is found beside it; a `product.toml` in the judged repository or in the current directory is never
read. `--task` and `--caller` are optional and recorded in the ledger. The checks are compiled on the head tree before
touching the witness; a head that changed the promise file is `bad-objection`. A repeated input is answered from the
ledger, and at most eight distinct inputs per witness digest, path and function are allowed; a ninth gets `error` and is
recorded. `bad-objection` costs no question. The ledger is refused (before any answer) when it lies in the product, work
or witness tree, is a link, has a damaged line or cannot be locked.

### The objection file

`objection.json` is one strict UTF-8 JSON object with exactly the keys `path`, `function` and `given`; comments, duplicate
keys, a UTF-8 BOM and other keys are refused. The whole file is at most 16 KiB and is a regular file, not a symlink or a
special file.

- `path` is a product-relative `.c` file under a `promises` directory, at most 1024 bytes.
- `function` is one `PROMISE` name in that file, at most 128 bytes, and a C identifier.
- `given` is a JSON object of at most 64 members nesting at most 8 deep. Its keys and the keys of nested objects are C
  identifiers.

Values are JSON integers, booleans, strings, arrays and nested objects; `null` is only for a null pointer. Integers are
written as exact decimal C constants and never pass through `double`; integers outside `-2^63 .. 2^64-1` are refused.
Strings initialize character arrays byte by byte. No C text is accepted, and non-null pointers, unions and values that do
not fit `struct f_given` or the rendered fields are refused. The generated C contains only gate-written numbers, booleans,
braces and escaped characters, with field names checked as C identifiers; no byte of the file is copied into it as it is.
The generated initializer is compiled against the promise source and the head's headers in a step of its own. Every fault
of the file itself, an unknown path or function, or a value that does not fit gives `bad-objection`, and may name the key
at fault; a failure of the build or run gives `error`.

### The words

The answer file holds exactly one word and a newline, with no value, line, reason, compiler output or witness path:

| Word | Meaning |
|---|---|
| `outside` | `requires(given)` is false; `run` is not called |
| `confirmed` | `requires(given)` is true, `run` ran, and `ensures(given, got)` is false |
| `not-confirmed` | `requires(given)` is true, `run` ran, and `ensures(given, got)` is true |
| `bad-objection` | the file is at fault: format, unknown path or function, or a value that does not fit `struct f_given` |
| `error` | anything else: build failure, crash, timeout, signal, missing or malformed result |

The generated harness calls `f_requires`, then `f_run`, then `f_ensures` through the same `CTEST_PROMISE_STEPS` macro that
`PROMISE(f)` uses in `ctest/promise.h`. It writes a nonce-framed result to a dedicated result descriptor, never to standard
output and never through its exit status, so a tested function that prints the answer or exits with 0 cannot fake it. A
hostile function in the same process can still inspect the process memory or descriptors, discover the nonce and descriptor,
write a forged frame, close the descriptor, crash or hang; the token protocol hides nothing from code that shares the
process and does not neutralize a hostile witness.

### For the implementer

```
If a promise looks wrong, do not edit files under a promises directory.
Do not change a promise to make your code pass.
Write one objection file: a JSON object with "path", "function", and one "given".
Put it outside the repository in the hand-off area your task names; at most 16 KiB.
Use field values only: exact decimal integers, strings, arrays and objects; no C code.
The gate may run your input on its hidden witness, not on your code.
Its answer is one word: confirmed, not-confirmed, outside, or error.
bad-objection means the file itself is at fault, it says which key, and it costs no question.
confirmed means the input meets requires and the witness fails ensures.
The answer shows no output, line or error text, and never changes your grade or passes it.
Answers are limited and recorded; do not probe the witness.
```

### For the promise author

```
You may change only files under a promises directory.
A confirmed objection is work for you: one input meets requires while the witness fails ensures.
Inspect the promise and the witness behaviour it names, then fix the promise or raise the witness issue.
not-confirmed means the witness meets ensures for that input; outside means requires refuses it.
error means the input, build or run could not be judged.
An objection never changes a grade and cannot justify a change outside promises.
Do not use an objection as an approval, baseline or test result.
The owner and orchestrator see the objection record; you see confirmed objections and their inputs.
```
