# What the build files call and load (`tools/buildfiles.sh`)

The checks of the gate see a target when a macro of the gate makes it. A build file that calls a rule of Buck2 directly, or a macro of its own, can build code that nobody judges. This check reads the `BUCK` files of a product and refuses that. It builds nothing.

```sh
BUILDFILES_ALLOW=LIST tools/buildfiles.sh [ROOT]
```

| rule | what it finds |
|---|---|
| `bad-call` | a `BUCK` file calls something else than a macro of `rules/c.bzl`, `glob` or a method of a list, a text or a dictionary |
| `bad-load` | it loads something else than `@gate//rules:c.bzl`, or gives a macro of the gate another name |
| `bad-statement` | it uses `native`, `def` or `lambda`, or the name of a macro without calling it, which could give the name another meaning |
| `forbidden-file` | the product has another file that tells Buck2 how to build: `*.bzl`, `*.bxl`, `PACKAGE`, `TARGETS`, `BUCK.v2`, `.buckconfig`, `.buckconfig.d/` and the like; or a submodule other than `gate`, or a linked folder, whose files git does not name here |
| `unread` | a text of several lines or without an end, or a line with a CR inside, which this check does not read |
| `stale-row` | a row of the product's list that nothing needs any more |

Two things are refused although they do no harm: the name of a macro as the name of an argument (`f(glob = 1)`), and a tracked file, anywhere, with a tab, a new line, a quote or a backslash in its name. The first is a finding, the second ends with 2.

It prints one line for each finding and a last line with the counts. Exit 0: no finding; 1: findings; 2: it cannot judge.

## The list of a product

A product names what it needs besides the macros, one row for each: kind, name, place and reason, with a tab between them. The list belongs to the files that only a second reader may let change.

| kind | name | place |
|---|---|---|
| `call` | the macro or rule | the folder whose `BUCK` files may call it, or `*` |
| `load` | the file, as the `load` names it | the same |
| `file` | the path of a file that is otherwise forbidden | `*` |
| `folder` | a folder that is not part of the product, such as trials | `*` |

## What it does not judge

- What an allowed file does. A `*.bzl` in the list can call every rule, so read it. Its `load` may also give the name of a macro of the gate to one of its own.
- The arguments of a macro. The macros check those themselves, and the `buckfiles` gate of a grade is stricter: it refuses lists with a name, too.
- A method by its name: `x.genrule()` passes, because Starlark gives a build file no value that has a rule as a method but `native`, and that is refused.
- Files that git does not know. They are not in the commit.
