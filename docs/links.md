# What the build files name and the sources use (`tools/links.sh`)

A module is easy to change when it names exactly what it uses. This check compares the dependencies in the `BUCK` files of a product with the `#include` lines and the names of its sources. It builds nothing.

```sh
tools/links.sh [ROOT]
```

| rule | what it finds | what to do |
|---|---|---|
| `missing-export` | a public header of a library includes a header of another target, or an inner header that does, and the library does not offer that target on | name it in `exported_deps` |
| `needless-export` | a library offers a dependency on, and none of its public headers includes a header of it | move it from `exported_deps` to `deps` |
| `unused-dep` | no file of the target includes a header of the dependency or names a function of it | take it out |

It prints one line for each finding and a last line with the counts. Exit 0: no finding; 1: findings; 2: it cannot judge.

## What counts as a use

- An `#include` of a header that the dependency offers, in any file of the target.
- What an inner header (below the `src/` of its package) of another target includes: that header is open to tests only, and its target does not offer on what it needs.
- What a header includes that no library offers: it is a part of the target that includes it, whether the target names it or not.
- The name of a function or a variable that a `.c` file of the dependency defines, in any file of the target, also in a comment. So a use is never missed, and a stale comment can hide an unused dependency.
- A definition that the headers of the dependency do not show, as `main` or a function that stands in for one of the system: the linker takes it without a word in the sources.

A type or a constant that reaches a file through the header of another target is no use: that target offers it on.

## What it does not judge

- A dependency that a macro adds and that no build file names.
- A target with a source that a build writes, and a dependency on one: what those files include is not known here.
- Folders with the name `plants`: their mistakes stand there on purpose.
- Targets outside the product, and who may depend on whom ([layering.md](layering.md)).

A dependency in a list of its own (`_DEPS = [...]`) is a finding only when no target of the package that takes the list uses it.

## In a product

`BUCK2` names the Buck2 to ask (default: `tools/buck2` of the gate), `LINKS_CONFIG` a file for its `--config-file`. Run it in the checks of every pull request, on the whole product: a change in one header can make a dependency of another package needless.
