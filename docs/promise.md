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
- `f_run` only calls the function. The check of the callers refuses any other body ("Checking calls from a caller").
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
library read one text. A source that is not the same text in every flavour is refused ("One text, one program").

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

### The C that a proof may hold
Code that a proof reaches holds only C from this list. Everything else is refused with its kind, its place and a repair, also a
construct that a later clang brings: the runner asks for each node of clang's tree whether it is on the list, and a node without
a line there is never passed over. The lists are `promise/allowed_list.c`. They hold for all text that is read: the sources of
the module, callers and everything that they call, the promise itself with the helpers of its `requires` and `ensures`, and both
texts of a comparison. An enum, and a declaration of an unknown kind, count even when no function that the proof reaches names
them. A rule of "One text, one program" may still refuse a part of what is allowed here.

| What | Allowed |
|---|---|
| types | `void`, `_Bool`, the integer types up to 64 bits, enums, structs, unions, arrays of a known size, pointers to these and to functions. A member with a floating type may stand in a struct as long as nobody reads or sets it |
| statements | blocks, declarations, `if`, `for`, `while`, `do`, `switch` with `case` and `default`, `break`, `continue`, `goto` a name, `return` |
| expressions | integers, characters, texts in quotes, names, calls, members, elements, lists of values, struct literals, casts, `sizeof`, `_Alignof`, `offsetof` |
| operators | arithmetic, shifts, bits, comparisons, `&&`, `\|\|`, `!`, `~`, `&`, `*` |
| `=`, `+=` and the like, `++`, `--` | as a statement, and in the first and the third part of a `for` |
| `++` and `--` as a value | with an integer that is a variable, a member or an element, and no `bool`, enum, pointer or bit-field |
| `,` between expressions | in the first and the third part of a `for` |
| `?:` | with two integers or `bool`, with two pointers of one type (but for `const`, or `NULL`), and with two structs when the whole result starts an object, is assigned, passed or returned |
| a struct that is a value, such as the result of a call | as a whole: to start an object, to assign, pass or return it. A member is read after the struct is in a variable |
| conversions | between integers, to `bool`, to `void`, from arrays and functions to pointers, and between pointers |
| `offsetof` | of a struct, a union or a typedef outside of every function, with members and numbers as indexes. The prover reads the number of the compiler, and gives no answer when its own is another one |
| attributes and words of a declaration | `unused`, `warn_unused_result`, `always_inline`, `noinline`; `static`, `extern`, `inline`, `const`, `_Alignas` |

So there is no floating number, no `_Complex`, no vector, no integer of more than 64 bits, no `_Noreturn`, no `register`, no
statement as an expression and no address of a label in code that a proof reaches. Put such code into a function of its own that
the proof does not reach, or use integers.

**Constants.** The prover and the compiler each work out an enum constant, the size of an array, an alignment, a `case` label, the
index before a value in a list, and the size of a struct with the places of its members. In all of them no floating number may
stand, wherever it is written and whether the proof reaches it or not: a fault in an enum or in a declaration of a kind that is
not on the list counts for every source of the proof. And the prover gets the number of the compiler as a check: when its own is
another one, there is no answer. A plain number and the bare name of an enum constant need no check. A constant whose number the
compiler does not give is refused. So is the size of an array that names an object, other than as the operand of `sizeof`, and with
it every array of variable length: that is no constant expression in C. In the other constants an object has no rule of its own:
where the prover cannot work the constant out, the run ends in exit 2, and where it can, the number of the compiler is the check.
The structs and arrays of a system header are not compared.

**The words of a promise.** `requires` and `ensures` judge the module, so they may not ask it. In both, and in all that they call,
stand only the parameters, functions and constants of the promise file, listed functions of the C library, and what a header
gives as text: types, macros, enum constants, `static const` objects and `static inline` functions. A function without a body
there, and an object that another file may set, are refused. The people who write the module may change its header too, but its
words are part of both texts of a comparison, so a changed value or body there counts as a changed promise. `run` calls the
module, and it has no such rule.

They may not change what they judge either. `requires` and `ensures` change their own variables and nothing that lives on after
them: no memory that a parameter leads to, no static data, nothing volatile. A function that they call may fill the memory that it
is given, when that is a variable of theirs. A call through a pointer to a function counts as a change, because the text does not say
what it does, and so does one that may stop the program (`rigor_require`, `__builtin_trap`). The same holds in a proof, on both sides of a comparison and in the check of callers.

### One text, one program
A proof stands only for a library that is the same program. The runner reads the promise and the sources with the pinned
clang (`-ast-dump=json`) and refuses a text that the prover and the compiler could read as two programs. A refusal is a
verdict, `refused`, with exit 1: the result names the file, the line, what is wrong and what to write instead, and holds no
promise. The text of a system header is exempt, and a macro of a system header counts where it is used. A line marker does
not make a text one of a header, not even with the path of a real one: the runner reads the same headers with the pinned
compiler, below the pinned sysroot and the folder of the compiler, and only a part with exactly the words that it finds there
is exempt. A text that calls a file outside of these folders a header of the system, as `#pragma GCC system_header` does, gets no
verdict: exit 2. It also has to stand between two complete declarations. A pragma works on all text after it, so a header that holds
one is exempt only as a whole, from its begin to its end, and only when none of its pragmas is still active there. Everything
else is text of the product and keeps every check. Some rules hold for a header too, because they are about values, sizes and
alignments: those on lists of values, on unions with one member or with bytes at their end, on `_Alignas`, and on `_Atomic`.
Refused are:

| What | Write instead |
|---|---|
| `_Generic` | a function for each type |
| a source whose text is not the same for a program and for a shared object | the same code for both |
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
| a list of values, wherever it stands, for a union and a member that does not fill it: the bytes behind that member have no value. A union that a list leaves out is zero as a whole | the value for the largest member, or a struct |
| a `goto`, a `case` or a `default` that leads past a declaration into the scope of its variable | the declaration before the jump, or in a block of its own |
| `_Atomic`, also in a header that the text includes | the type without it |
| a constant whose number the compiler does not give, such as the size of an array that the program works out, and a struct that no text can name again | a number with a name in an enum outside of every function; a tag for the struct |
| an object in the size of an array | the number, or a name for it in an enum or with `#define` |
| a struct or a union without a name behind a pointer that is a member | a tag for it |
| a struct, a union or an enum with its parts inside of an expression or a parameter, as in a cast | the declaration on its own, and its name there |
| `__func__` and its relatives in code that a proof reaches, or outside of every function; in other code, such as an `assert` there, they may stand | the text in quotes |
| a text with a date or a time in the form of `__DATE__`, `__TIME__` or `__TIMESTAMP__`, in the same places | a value that is handed in, or another form |
| the address of a member of a struct that holds one of these, when the program also moves pointers of the member's type | the address of the struct, or a copy of the member |
| a struct assigned from another assignment, `first = second = value` | one statement for each copy |
| two `_Alignas` for one name | the strictest one |
| `_Alignas` for a pointer, or for a struct or a union that is defined in the same declaration | a type with a name of its own |
| a calculation, a size or an alignment with a type that the gate does not know, such as a complex number | integers, `bool`, enums, structs and pointers |
| one name that two files declare in different ways | one declaration in a header |
| an object that lasts for the whole program, may change, and has a const member at any depth | no `const` on the member, or the whole object const |
| a compound literal outside of every function that may change | a variable with a name, or a const literal |
| a compound literal whose address is kept, in the head of a loop or in a function with `goto` | a variable before the loop or the label |
| `++` and `--` of a floating number | an integer |
| a floating value that static data starts with, when it is computed and not finite, or cannot be followed | an integer |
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
`strcmp`, `strncmp`; `memcpy`, `memmove`, `memset`, `memcmp`; and the built-ins `__builtin_expect`, `__builtin_trap` and
`__builtin_{add,sub,mul}_overflow`. The table is `promise/library_rules.c`.
To add a function, add its line there and a file of the same name with edge values to `selftest/promise/library/`;
`selftest/promise.sh` holds both together and runs every value on the machine and through the prover.

**Values that C leaves partly open.** The prover's copy of the text keeps what C fixes and leaves the rest free, so a promise
that needs more than C says is `violated`:
- `memcmp`, `strcmp` and `strncmp` return a number of the right sign and of any size;
- two pointers to different objects are unequal, except when one of them does not lead to a living byte (one past the end), or
  when a text in quotes or a compound literal may share its storage with another object of the same bytes;
- the size of a copy or a fill stays inside the member that the pointer names, and takes whole objects where a pointer is in them.

**What C leaves undefined with pointers.** The prover gives an answer to some expressions for which C has none, so the copy of
the text asks first, and a promise that needs such an answer is `violated`:
- a call through a pointer needs a function there, also when the pointer comes from a table with only one function in it;
- two pointers are subtracted only inside one object, and only when whole elements lie between them;
- the address of a member or of an element, and a row of a table, needs the whole object there, even when nothing is read. Only
  the address of an element itself may be the one just behind the last of its array;
- an index for an array with a known number of elements stays inside that array, also when the array is a part of a larger object;
- a struct is not copied onto a part of itself;
- a function that gives a value does not end without a `return`.

A variable without a first value is open for the prover, each time the program comes to its declaration. The release build sets it to zero there, so a
proof holds for that value too.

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
are gone before the prover reads the text: the command that writes that text is the one that compiles the object. For a comparison see "The text of a base".

The release build compiles a source in more than one flavour: plain for a program, and with `-fPIC` for a shared object. Such a flag
changes macros of the compiler, so a source can be two programs. Every action that writes a text for a proof, a comparison or the check of
the callers therefore preprocesses in each flavour of the toolchain, whether a shared object holds the module or not, and compares
the texts byte for byte. Only the number that counts the macros of the compiler itself is left out. When they differ, two lines in front
of the text say so, with the digest of the other text and the first place that differs. The runner refuses such a text: a proof
of it is `refused` and a comparison is `undecided`, and both name the file and the line. In a check of the callers the calls that it concerns
are `undecided` with reason `construct`; the finding names the call, and only the output of the runner names the place of the difference. `rigor-scan
promise_scan`, which takes no more than the names of the promises from a text, passes over the two lines. When one flavour cannot be preprocessed,
there is no text.

`selftest/promise.sh` compares the whole commands, as `buck2 aquery` shows them, of each text with those of the objects that the build
links. Three things differ, each with a reason in `selftest/same_commands.jq`: where the result goes, `-E`, and `-DCTEST_PROMISE_PROVE` for
a promise. The level of optimisation, the macros, the header maps and the flags of a library are the same words. There is no link-time optimisation.
`selftest/files.sh` looks for a text that a rule makes in another way.

A proof is about the Linux release build. These compile other texts, and a proof says nothing about a difference there: Android and
WebAssembly, and the modes for sanitizers, coverage and fuzzing. In a grade, the base side of a comparison has no objects: it is preprocessed with the
release flags of the gate and the same flavours, by the same script as the head. So an old text without the two lines is one text in both
flavours, and `kept` is about both. When the promise changes and either side has the two lines,
the comparison is `undecided`, also when the change is the repair. A promise that has them and does not change is `promise-kept`; with `prove = True` its proof refuses it.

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
  The tree has no mark of its end, so the runner adds a last line of its own to the text, and a tree without that line exits 2.
- The names and files that the runner adds to a text belong to it: no source and no promise may have a name that begins with
  `ctest_value_`, `ctest_offset_`, `ctest_text_end`, `ctest_callers_`, `ctest_original_`, `ctest_prove_`, `ctest_meets_`,
  `ctest_cmp_`, `__gate_` or `_cg_`, or a line marker with a file of the runner or with an escape in its name. What the compiler
  answers to the runner counts only at the place of the question, in the same order, and with no answer left over.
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
leaks. Time and memory limits live in one place (`promise/limits.h`: 120 s of processor time, 2 GiB address space, 64 MiB output,
or 256 MiB output for the caller check). A prover that has not ended after an hour is a fault and never an answer.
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

## Checking calls from a caller (`run --callers`)

The runner also checks the functions of a module against the promises of the functions that they call:

```text
run --callers --every-caller (--promise | --promise-here) FILE.i ...
    --source FILE.i --source-path PATH ... --unwind N --out OUT
    --cbmc PATH --cpp PATH --sysroot DIR [--arch ARCH] [--cost FILE]
```

Each `--promise` is a preprocessed promise file, and each `--source` is a preprocessed module source with its shown path.
`--promise-here` is a promise of this module: the sources must define its functions, otherwise the runner exits 2. The callers of a function
are in its own module and in the modules above it, so a promise that stands on a module above would leave callers unasked. Exit 0 means every
reported call is `shown`; exit 1 means at least one call is `not-shown` or `undecided`; exit 2 means no verdict and writes no result file.

Each call in the result has `callee`, `file`, `line`, `word`, and, when relevant, `reason`, `input` and `under`. A call is named by the file and line the prover reports for it;
two calls on one line share the worse word. Undecided calls are counted in the result and make the run exit 1, because a
call that was not shown must never be read as shown.

For every promised function `f`, the runner makes the callee instead of rewriting call sites. The harness defines `f`
with the prototype taken from the promise text: it stores the arguments that `f_run` binds to `given`, checks the
bindings, asserts `f_requires`, calls the state functions below, and returns any value of its type. A module source
definition of `f` has its definition name token changed to `ctest_original_f`; prototypes and calls stay. The runner then
verifies with the prover's own symbol table that no source still defines `f` and that exactly one source defines
`ctest_original_f` where one was renamed; otherwise it gives no verdict.

The binding comes from `f_run`, whose parameters are `given` and `got`. Its body may hold one call of `f`, with the result dropped
(`(void)f(...)`) or stored in a member of `got`, and before it `(void)given;` or `(void)got;`, and nothing else: a condition, a second call or a
`return` would prove `f` for fewer uses than its callers make. Each argument is `given->member` or `(type)given->member`, and no member is used
twice. The stub assigns each bound member from the argument, asserts that converting it back gives the argument
unchanged, leaves other members free, and asserts `f_requires`. `f_requires` only asks: it may change nothing that lives on after it and may
not stop the program. A constant, a calculation, a pointer, array, or struct argument, a step between a whole and a floating number on the way
to a parameter (`-0.0` equals `0.0`, but no whole number gives it), any other form, or an `f_requires` that does more than
ask leaves `f` without a valid binding, and its calls are `undecided` with reason `binding`. An `f_requires` that reads data that can change, such
as a `static` variable of the promise file, has no valid binding either, because a call and the function that it enters may see two different values: its
calls are `undecided` with reason `state`. The repair is a parameter, or a `const` object, in place of that data. Two promises for one function give
exit 2 with the name of the function, because a call is checked against one of them: keep one. A value that no `given` can represent, such as 300 assigned to a `uint8_t` member, is not shown. When a
promised function without a valid binding is called anywhere in the proof, no call of this caller may be `shown`; calls
that would be `shown` become `undecided` with reason `binding`, or `state` when that is why there is no binding.

A caller starts with any value for each scalar parameter, with static and global data arbitrary (`--nondet-static`). When it is a promised
function with a valid binding, its own `requires` is assumed for these values, through the same binding that its callers are asked with. So
what is assumed here is asked of every caller, also of a call of the function in its own body and of functions that call each other. Without a
valid binding nothing is assumed. What is shown in this way holds only as long as every use of that function keeps its `requires`, and the other
modules are not in this run. So such a call names its condition: `under` is the name of the caller whose promise was assumed. The runner then
checks the caller once more without the assumption, and a call that is shown there too has no `under`. The judge settles the conditions over
all modules ("What rests on a caller's own promise"). A pointer or struct parameter makes all its calls `undecided` with reason `caller-input`.

A promise says nothing about mutable static data. Each source text and each promise file gets an appended runner-named
function that calls `__CPROVER_havoc_object` on every mutable file-scope object of that file with static lifetime, taken
from the prover's symbol table (not `const`, not the prover's own), so every such object can hold any value after a
promised call. Every stub calls all of these functions before it returns. A mutable static object inside a function
cannot be named from there, and a mutable static whose type holds a pointer can hold an address into the caller. The
reason `state` also covers an address of the caller hidden in something that is not a pointer, read from the prover's
goto program and symbol table on code reached from the caller (not the harness): a typecast from a pointer to a type
that is not a pointer, except a conversion to a truth value; a typecast from a pointer to a type that holds a pointer to
a pointer to a type that holds none, `void` and character types included, and, when a source or promise file
has a mutable static object, the cast the other way; or an expression that reads or writes a member
of a union type with a pointer member and a member without one. Prover-added instructions such as
`__CPROVER_dead_object` and `__CPROVER_deallocated` do not count. When any of these exists in a source or promise file,
every call that would be `shown` becomes `undecided` with reason `state`. After the texts are built, each mutable static
object of the symbol table must be either set by one of these functions or lead to `state`, otherwise the runner exits
2; a name collision with a runner function also exits 2.

A trap from `rigor_require` or `__builtin_trap` ends the path and is not a fault, because the call behind it is not
reached. A called function without a body makes the calls `undecided` with reason `no-body`, naming the function; the
prover would otherwise treat it as having no effect on memory. `abort`, `exit`, `assert`, and `malloc` make calls
`undecided` with reason `construct`, as do calls through a function pointer to a promised function. Every `FUNCTION_CALL`
in the prover's goto program to a promised function that lies in the caller itself, whatever file a line mark names, gets its own
`undecided` entry with reason `construct` when the caller text showed no call at that file and line, such as a call
through a file-scope function pointer or a table of them. When the caller's input is bad no program is built; a source
use of a promised function name outside a call and outside its definition and declarations still gives one `undecided`
entry with reason `construct` at that use. Calls in helpers belong to the check of the helper: they get no entry here,
so the answer about a caller says nothing about the calls in its helpers. A call that no input
reaches is `undecided` with reason `unreachable`; a call is reached only when every coverage goal that holds its line is
satisfied. A proof that exceeds the unwind bound is `undecided` with reason `bound`; a property that the prover leaves without an
answer is `undecided` with reason `no-verdict`, and so is a call beside a `not-shown` call of the same function, when the proof names only the
other one. Text that the proof mode refuses because the prover and the compiler may read it
differently makes every call `undecided` with reason `construct`.

In this mode unsigned overflow and conversions between integers are defined operations and are computed as the machine computes them,
so they are no fault. Any other fault in the caller (bounds, pointer, signed overflow, division, shift, a number with a fraction that
does not fit the integer type it is given to) turns the
calls that would be `shown` into `undecided` with reason `caller-fault`, and the result names the file and line of that
fault once as `fault`. `not-shown` is said only for a failing `ctest_callers_requires_*` assertion or a fault inside the
evaluation of the predicate, and always carries an `input` for the promise's `given`.

One bounded proof checks one caller and all its calls to promised functions. Each call's word is `shown` only when the
proof reaches it, all paths reaching it satisfy the promise, and its binding exists; `not-shown` carries a concrete
`input` for the promise's `given`.

### All callers of a module

The runner checks every function defined in a `--source` whose text, or
whose program in the prover, uses the name of a promised function, in the order of file and line. A promised function is
also a caller when it calls itself or another promised function. Each caller is checked with fresh state: no
result of one caller can change the answer about another. A `main` is a caller like any other. A failure of the runner or a limit of its own tables (for example too many calls in one
function) exits 2 without a result file, for whichever caller it happens.

A use of a promised function's name outside every function, such as a table or an initializer, is an entry with `caller` null, word
`undecided` and reason `construct`, and the call through it is an entry of its own. Two `static` functions with the same name in different sources are separate callers, each with its own
answer. When two sources include the same `static inline` function, one entry per place in a file is enough when both
answers agree; when they differ, the worse answer counts. A call that the prover sees and no caller lists is
an entry of its own with `caller` null. At the end the runner counts once more, in the syntax trees of the compiler: when a use of a promised
function has no line in the result, it exits 2 and names the place. `--cost FILE` counts the prover processes of all callers
together.

Before the prover starts, the runner scans every source text for the name of a promised function as an identifier token after
preprocessing (not in strings or line marks). When no source names one, the result has no callers and exits 0 without starting
the prover. A declaration of a promised function is a mention; when every mention is only a prototype that the reader knows,
there is no call either and the prover does not start. If a mention is not certainly a prototype, the prover runs. The text
checks on a source still run in both cases.

A construct is what `source_guard.c` refuses (such as `volatile`, `__builtin_va_arg`, `__builtin_popcount`, an alias or another
refused word or attribute) and everything that "One text, one program" refuses, in a source or in a promise file. All refusals go through
one function (`promise_refuse` in `refusal.h`), which gives them to the check of the callers together with their place, and
`selftest/promise.sh` asks for a caller with each kind of them. The log of the run names the rules of the refusals in one line
(`promise: constructs: bit-field, evaluation-order`). A construct does not end the run:

- In a definition of a function it makes the promised calls of that function `undecided` with reason `construct`, and those of every
  function that can reach it by a call. All of these calls are still listed.
- When the address of a function with a construct is taken, or its name stands anywhere but at the start of a call, every function that
  calls through a pointer counts as one that can reach it.
- Outside of every definition, or where the reader cannot say which function it belongs to, it makes every promised call of the module
  `undecided` with reason `construct`.
- A refusal that is about the whole program, or about a promise file, makes every promised call of the module `undecided` with reason `construct`:
  for example a name that two sources declare in two ways, or a list that gives one place two values, of which the compiler names
  only the first in each file.
- A construct in a function that a caller cannot reach changes nothing for that caller.
- A refusal inside a `_Static_assert` outside of every function changes nothing for a caller: the compiler decides the assertion, and no function
  holds it. An assertion with a brace, a pragma or another semicolon in it is not taken as such.
- The name of a member (`entry->alias`, or `const char *alias;` in a struct) is no construct, whatever word it is.

Values that the two readings leave open ("One text, one program") are open for a caller too: the same functions stand in the texts that the
prover reads here. They also ask whether C has an answer at all, for example before a call through a pointer or a copy of a struct. When
one of them finds none on the way to a call, in a source or in a promise, that is a fault like any other: reason `caller-fault`. A function with a construct keeps its text, because its calls are `undecided` in any case.

Some constructs give a name to a symbol: an assembler name or text, `alias`, `weak`, `weakref`, `ifunc`, `symver`, `import_name` and
`export_name`, and the pragmas for them. Their strings are joined and their escapes read, and the names in them and in their declaration are
compared with the promised functions. When one can name a promised function, or cannot be read with certainty, the runner exits 2. A construct
that surely names something else is treated like any other. The headers of the pinned tools have constructs of their own, which are not
constructs of the module, but the names that they give to symbols are read and compared in the same way. Which header is one of the tools'
is decided as in the other modes: by the words that the pinned compiler finds in its own headers. The compare mode
refuses every construct of `source_guard.c` with exit 2.

When the prover ends by its limit of time, memory or output for one caller, all of that caller's promised calls are `undecided`
with reason `no-verdict`, and the other callers keep their answers. No other failure becomes an answer: output that is cut, damaged or
disagrees with itself, an end that the prover does not explain, and a failure or a limit in a step that all callers share, such as the list
of the calls in the whole program, exit 2.

Prover output is read as it arrives: the output buffer grows with the output up to the limit, and the JSON node pool grows
with the input up to 8388608 nodes. Exceeding either limit is an error that names the limit, and truncated output is an error
that says it is truncated. Raw control characters below 0x20 are accepted inside a string. Symbol and type names are read whole up to 4096 bytes, so two long names that differ only at
their end are never taken for the same; a symbol the check does not need may be skipped only after its whole name is known, and
a longer name that is needed is an error that names the limit. Where it is safe, the prover is asked for less output: the goto
audit drops functions unreachable from its entry.

The result is one line of canonical JSON (schema `promise-module-callers/2`) with `callers` (sorted by file, line and
caller; each entry has `caller`, `file`, `line`, `calls` (sorted by file, line and callee), and `fault` when the caller has
one), `counts` (`callers`, `calls`, `shown`, `not-shown`, `undecided` and `undecided-reasons`, an object from reason to
count), `schema`, `sources` and `unwind`. The reader knows ordinary function headers: attributes in front, between the
type and the name, or after the parameter list (`__attribute__`, C23 `[[...]]`, `_Noreturn`, `static inline`,
`extern inline`, `__inline__`, `__extension__`), struct, union and enum definitions or names in the result type,
pointer results and qualifiers, a parenthesized name, and functions returning a function pointer or an array pointer.
Old-style parameter lists and headers the reader does not know stay an entry with `caller` null and reason `construct`:
a call is never left out, and the reader does not guess a name. Exit 0 means every reported call is `shown`, also when
there is no call; exit 1 means at least one call is `not-shown` or `undecided`; exit 2 means no answer and no result file.

## Judging callers of a module (`judge promise-callers`)

The judge `promise-callers` takes the roles `plan` and `results`. The plan is one JSON document with `schema` 3,
`modules` and `exports` ("Functions that leave the product"). In `modules`, each module with a graded source has `module` (its label), `files` (every file a call
can stand in), `sources` (each graded source with its `path` and the `preprocessed_sha256` of its text, in the order of the
paths), `promises` (the promised functions it can call) and `result` (the path of its result file inside the results directory, or `null` when
the runner gave no answer; `why` then may say its reason). A module of which nothing was read has only `module`, `promises` and `unread` = `other-platform`. The results
directory holds those result files. An entry of `exports` has `target` (its label), `promises` (the promised
functions that it links) and `names` (what it hands to code outside; without this field that is everything); neither list is empty. A plan that is not valid, a module or a target named twice, a
duplicated file or promise list, an `unread` that the judge does not know, or an unreadable plan or results directory is an internal error.

Every module of the plan must have exactly one result. A `null` result, or one whose file is absent, is
`caller-result` with reason `missing-result`. A result that is there and cannot be read is a failure of the machine and no finding: the judge ends with exit 2. A result whose path is outside the results directory, or shared by two
modules, is `foreign-result` or `doubled-result`. A file in the results directory that no module names is
`unknown-result`. A result must be a valid `promise-module-callers/2` document: its schema, shape, sources, unwind,
call entries and counts must be intact; its caller files, call files, fault files and sources must be files of its
plan, its callees must be promises of its plan, and its counts must agree with its entries. An `under` stands only at a `shown` call, and is the
name of its caller and a promise of the plan. A result of an older schema does not say what its answers rest on, so it is refused (`wrong-schema`). Its sources must be exactly
those of the plan, with the same digests: a source that was not read is `other-sources`. A damaged, foreign or
miscounted result is a `caller-result` error with a reason, never silence.

Each call with word `not-shown` is a `caller-not-shown` error finding carrying `module`, `caller`, `function`, `file`,
`line` and `input`. Each call with word `undecided` is a `caller-undecided` information finding carrying `module`,
`caller`, `function`, `file`, `line` and `reason`. A `shown` call is not a finding; it is counted. Metadata carries the
counts `callers`, `calls`, `shown`, `not-shown`, `undecided` and `undecided-reasons` over all judged results and the exports. A
finding of `caller-result` or `caller-not-shown` has severity error and fails the gate.

A module with `unread` was not read, because it is compiled for another platform: a `caller-module-unread` information finding, counted in the
metadata as `modules-unread`.

### What rests on a caller's own promise
A call with `under` = `g` is `shown` only if every use of `g` keeps the `requires` of `g`. The judge has the results of all modules, so it decides that:

- When one use of `g` in any module is `not-shown` or `undecided`, each call under `g` becomes `undecided` with reason `own-promise`. That is then
  an undecided use of its own callee, and so on until nothing changes.
- A module that can call `g` and was not read, or has no good result, counts as an undecided use of `g`.
- A target that hands `g` to code outside of the product counts as an undecided use of `g`.
- What is left stays `shown`, and the metadata counts it as `shown-under-own-promise`.

Functions that call each other may all stay `shown`, although each rests on the promise of the other. Take the first call in a run of the
program that breaks a `requires`. It stands in a function that is shown without a condition, and then it cannot break one, or in a function `g`
that is shown under its own promise, and then `g` was entered by an earlier call that broke the `requires` of `g`. But this call was the first. So
there is none, as long as every way into these functions is a use that the check has read.

These ways into a function are not read: modules of another platform (they count as an undecided use), and tests, fuzz targets, simulations and the
programs of `c_perf` and `c_model`, which are no part of the product and count as nothing. Code outside that gets a function from the product counts as an undecided use (below). A name that a program looks up while it runs is not seen. The check looks at one thread: it does
not ask what a second thread changes between the `requires` and the use of a value.

### Functions that leave the product
A page that calls a WebAssembly module, a program that loads a shared object and an app that holds an Android object call functions of the product,
and no result names these calls. So each promised function that a target hands to code outside is a `caller-undecided` finding with the reason
`exported`. Its `module` is the target and its `caller` is `null`, and it has no `file` and no `line`. It is counted as a call, and it is a use
that is not shown: what rests on the promise of that function becomes `undecided` with reason `own-promise`. It is information and fails nothing.

What a target hands out depends on its kind. `rules/grade_exports.bzl` has every kind of rule:

| Kind | What it hands out |
|---|---|
| `c_wasm`, `c_android_so` | the names of `exports`, also when the target has no source of its own |
| `c_shared` | its `symbol` |
| `c_library`, `c_event_module` | when a module or one of the targets above links it: nothing of its own. When nothing of the product but tests, fuzz targets, simulations and the programs of `c_perf` and `c_model` links it, it is there for somebody else: every promised function that it links |
| every other kind | nothing: a program hands out no name, and an APK holds a `c_android_so` |

A name counts only when it is a promised function that the target links. A kind that the file does not have ends the grade of a product with a
proved promise, and `selftest/files.sh` compares the file with the rules.

What this does not show: a library that the product links itself and that another repository links too looks like any other library of the product,
and its `visibility` does not tell, because nearly every library is `PUBLIC` for its mutants. And the check reads a library as the release build of
the grade compiles it. What stands under an `#ifdef` for Android or for WebAssembly is not in that text, so a call there is not read and nothing names it.

### In a grade
The gate `promise-callers` runs in every role after a clean `build`, on the head. The promises are those with `prove = True` at the head; without one
the plan has no module and the gate passes with zero counts. A module is checked when it is a `c_library`, `c_event_module`, `c_binary` or
`c_android_so` with sources of its own and it is, or links to, directly or through other libraries, the module of such a promise. Tests, fuzz
targets, simulations, promise targets and the programs of `c_perf` and `c_model` are no callers here. A module is given every such promise that it can reach, and its loops are unwound as often as the largest
`unwind` of these promises says, at least 16 times.

A promise belongs to the module that defines its function: the one dependency in the package that holds its `promises` directory. When that module does not define it, its check gives no
answer, which is an error, and a promise of a module without sources stops the grade.

`rules/grade_callers.bzl` declares the actions:

| Action | What it does |
|---|---|
| `caller_text` | one for each source of the modules and for each promise file: the text, its sha256 and the files that its line markers name. A source is preprocessed with the compile command that the release build gives it in its library or binary, headers and all, and in each flavour; the promise text is the one that the proof of `promise-weaker` reads. The line markers name the files of the product from its root, and the headers of the pinned tools in one way, so a text is the same in every grade |
| `caller_check` | one for each module: the runner with `--callers --every-caller`, and `--promise-here` for the promises of the module itself. Its inputs are the texts of that module, the promise texts that it can reach and the tools, so the check of an unchanged module comes from the cache. Exit 2 of the runner is the answer `null`, with its reason; any other end that is not 0 or 1 fails the action, and with it the grade |
| `caller_plan` | writes the plan, with the exports of every target. The digests in `sources` are those of `caller_text`, so a result that read another text is refused |

A source or a header that the build makes (`c_catalog`, `c_embed`, `c_enum`, the glue of a `c_event_module`) is part of the release build, so it is
read like any other. The build and the facts of a module must name the same sources, or the grade stops. A source that gives no text leaves its
module without a result, which is an error; `why` names the source. A `c_android_so` is compiled for another platform: `other-platform`. The
verdict names it; it does not say that the calls there are good.

A function that no source of the module defines has no body for the check, so a call in a function that can reach it is `undecided` with the
reason `no-body`, and an object that is defined elsewhere can hold any value.

No approval passes an error of this gate. The repair is a guard with `rigor_require`, a narrower value, or a promise of the caller's own whose
`requires` implies what the call needs; that promise is written in the role `promise-author`.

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
words or the two checks say, also when nobody changed it, and also for a promise that is new. A change from a refused text to an
allowed one is `undecided` as well, because nobody can say for sure what the old text promised: the reason names the place in the
old text, and the owner's approval for `promise-undecided` lets the repair through. A table of the runner that is full is a
failure of the runner (exit 2), never a shorter check.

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
| `new` | `f` appears only in `NEW.i`, and that text is not refused |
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
  sysroot or the folder of the pinned compiler) are treated as shared system headers only when their spans are byte-for-byte identical in both `OLD.i` and `NEW.i`; other text under the path of such a header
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
  Any predicate that changes static data makes the verdict `undecided`. This check stands behind the rule of "The words of a promise",
  which reads the text and refuses such a predicate before the prover runs.

`selftest/promise/compare/` holds the compare fixtures, and `selftest/promise.sh` runs them.

### Running in a grade (design note)
`rigor judge promise-weaker` judges the manifest; the later pieces add the grade step:
1. Assemble records every promise file of both sides with its target labels, bounds, promise names, `old_path` for a moved file, and the head proof result bound by path, prove and test text hashes, and bound.
2. Only when there are promise files, make a base archive; otherwise no base tree, preprocessing, prover or CBMC, and the judge emits one `nothing-to-judge`.
3. In one Buck2 action, unpack both archives under equal relative paths and preprocess with the pinned clang: old and new prove text with `-DCTEST_PROMISE_PROVE -E`, head test text with `-E`; record the sha256 values. The proof itself reads the texts of the release build (`[texts]`). The text of the head for the comparison must be the same, word for word, or the action fails ("The text of a base"). Missing files or a source that the release build cannot preprocess emit no result.
4. Run `gate//promise:run` only with the gate's pinned clang, sysroot, CBMC and limits; product code supplies no tool. A code of 2 or more, or a death by signal, fails the action with its status and none of the promise text, so the grade stops with exit 2 and never passes. A killed action or an empty result of a code 0 or 1 run remains missing-result data and also never passes.
5. Before any comparison, refuse a head pair whose test text and proof text differ outside the expansions of the macros of `ctest/promise.h`, for every compared target, proved or not. Compare whenever the preprocessed text differs, or the effective bound differs, whether a side is proved or only tested; a side without a declared bound uses `16` (`PROMISE_COMPARE_UNWIND`). Bind both paths and both text hashes. A head promise only tested after being proved is `promise-weakened` half `prove`; the scope names each side's bound or `none`, keeping an old bound. Check at the end that every merge-base promise is kept, weakened, undecided, not-compared, dropped, or lies in a file with equal texts and bounds, else `promise-not-compared` `not-judged`. A dropped promise scope ends `:dropped`; to move a promise between two files that both remain, remove it in one change with approval for the dropped promise and add it in a later change.
6. The `promise-proved` finding carries `unwind`, the head proof's bound that the judge checked against the manifest and the proof. The verdict lists one `proof-bound` assumption for each proved head promise, named `<path>:<function>` with that bound as `count`; two bounds for one name are refused as an internal error. `rigor verify` checks these entries against the `promise-weaker` gate and `core.inputs.promise_files`.
Without Buck2, action scheduling, archive unpack, worker sandbox, pinned tools, timeouts and cache behaviour are untestable; `selftest/promise.sh` covers the prover and compare.

### The text of a base
The base of a comparison is a tree of files without targets: no header maps, no compile command of its own. So the comparison reads both sides in one way
of its own (`rules/readings.bzl`), with all files of the tree present. The release build sees only the headers that its targets declare. The header maps of
the base would need a second build of the whole base in each grade. The gate does without: a text that could be another one there has no answer.

- The head is held against the release build. Each text of a promise, for the prover and for the test, has the same words in both ways,
  the names of files that `__FILE__` gives included. Otherwise the action fails and names the promise and the first difference, and the grade stops with exit 2.
- No text depends on the place where it is read, on either side. In the promise file and in every file of the product that it includes, in a branch that is skipped too,
  stand no `__has_include`, `__has_include_next`, `__has_embed`, `#include_next`, `__DATE__`, `__TIME__` or `__TIMESTAMP__`, and no name that is the
  first part of such a word, because `##` could make the word of it. The text stays the same when the folders of the headers have another order.
  It includes no file from outside of the product, the gate and the tools, and none with the name of a header that the build makes.

A head that breaks the second rule is an error like the first, also when the change does not touch it, so it never becomes a base. A base from before this
rule gets two lines in front of its text, and the comparison is `undecided`, also when the head is the repair. A promise that
includes a header which the build makes cannot be compared, and is an error.

`__COUNTER__`, `__INCLUDE_LEVEL__` and `__BASE_FILE__` are not refused by name: with the same files in the same order they say the same. No rule of the gate
takes macros or flags for one target. `selftest/promise_readings.sh` has a case for each of these, without Buck2, and `selftest/promise_grade.sh` the whole grades.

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
