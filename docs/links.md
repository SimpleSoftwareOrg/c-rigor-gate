# What the build files name and the sources use (`tools/links.sh`)

A module is easy to change when it names exactly what it uses. This check compares the dependencies in the `BUCK` files of a product with the `#include` lines and the names of its sources. It builds nothing.

```sh
tools/links.sh [ROOT]
```

| rule | what it finds | what to do |
|---|---|---|
| `missing-dep` | a file of the target includes a header of another target, and none of its dependencies hands that one on | name it in `deps` |
| `missing-export` | a public header of a library includes a header of another target, or an inner header that does, and the library does not offer that target on | name it in `exported_deps` |
| `needless-export` | a library offers a dependency on, and none of its public headers includes a header of it | move it from `exported_deps` to `deps` |
| `unused-dep` | no file of the target includes a header of the dependency or names a function of it, and no part that it links needs it | take it out; when the finding says `name ... instead`, the target includes a header that only came through this dependency, so name that module |

It prints one line for each finding and a last line with the counts. Exit 0: no finding; 1: findings; 2: it cannot judge. A file that cannot be read, a package without a build file and a step that does not finish all end with 2.

## What counts as a use

- An `#include` of a header that the dependency offers, in any file of the target. In quotes, the path may start at the folder of the file, at the top or at the package, in this order; in `<>`, only at the top.
- What an inner header (below the `src/` of its package) of another target includes: that header is open to tests only, and its target does not offer on what it needs.
- What a header includes that no library offers: it is a part of the target that includes it, whether the target names it or not.
- The name of a function or a variable that a `.c` file of the dependency defines, in the code of any file of the target. A word in a text counts too; a word in a comment does not. Constants and assertions are no definitions; a variable that stands behind them in the same line is one.
- For a program: such a name in a `.c` file of any part that it links, when that part does not link the dependency itself.
- A definition that the headers of the dependency do not show, as `main` or a function that stands in for one of the system: the linker takes it without a word in the sources.

A type or a constant that reaches a file through the header of another target is no use: that target offers it on.

## What it does not judge

- A dependency that a macro adds and that no build file names.
- A target with a source that a build writes, and a dependency on one: what those files include is not known here. A header that a build writes is known by its path, so it must be offered on like any other.
- A missing dependency or offer of a target that uses or offers an alias, or a target that is no C.
- Folders with the name `plants`: their mistakes stand there on purpose.
- Targets outside the product, and who may depend on whom ([layering.md](layering.md)).

A dependency in a list of its own (`DEPS = [...]`) is a finding only when no target of the package that takes the list uses it.

It reads lines and not C. Uses that it does not see, and each makes a false `unused-dep`:

- `#include NAME` with a macro.
- A function that a macro defines, or that is called by a name that a macro pastes together.
- A function that only an inline function in a header of another part calls, or a header that no target names.
- A library that links a module only for another part that it links. Only a program is looked at with all its parts.

Some includes give a `missing-dep` although the product builds:

- One that the compiler never reaches, below a false `#if`. Take it out.
- A header of the system in `<>`, when a library offers a file of that name from the top of the product.
- A header that comes only through a target of another cell.

When a public header of a library includes the header, `missing-export` alone names it: a dependency in `exported_deps` serves the library itself, too.

To take such a dependency out fails loudly, in the compiler or the linker. Write the include or the name in the source that needs it.

## After a repair

Do not expect the product to build when each finding is followed to the letter. A dependency that is no longer offered on, or an offered one that is taken out, can be the only way by which a *dependent* got a header. Run the check again after each repair: `missing-dep` names those dependents and the module that each of them needs. It does not name one that needs something only through an inner header of another target: there the compiler says it.

## In a product

`BUCK2` names the Buck2 to ask (default: `tools/buck2` of the gate), `LINKS_CONFIG` a file for its `--config-file`. Run it in the checks of every pull request, on the whole product: a change in one header can make a dependency of another package needless.
