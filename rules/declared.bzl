"""`<name>__declared` (#841): the files the compiles of one target can read, as a clang file system overlay.

Buck2 rebuilds an object when a declared input changes, so a header that is included and not declared would leave a stale object behind.
The farm gives a compile its declared inputs only; a compile that runs beside the sources finds every file of the checkout. The
overlay makes the two equal: clang sees the output tree (the toolchain, the header trees of the libraries, generated sources), the
target's own `srcs`, `headers` and `private_headers`, and the headers its `deps` export. Any other header is `file not found`.

The option is one of the target's compile flags, so its argsfile holds it, and the facts, the structure scan and the mutants, which
compile with that argsfile, are held to it too.
"""

load("@prelude//:paths.bzl", "paths")
load("@prelude//cxx:preprocessor.bzl", "CPreprocessorInfo", "CPreprocessorTSet")

def _reachable(ctx: AnalysisContext) -> list:
    """(the include name, the file) of every header the deps export."""
    infos = [dep[CPreprocessorInfo].set for dep in ctx.attrs.deps if CPreprocessorInfo in dep]
    joined = ctx.actions.tset(CPreprocessorTSet, children = [info for info in infos if info != None])
    return [
        (paths.join(header.namespace, header.name), header.artifact)
        for exported in joined.traverse()
        for pre in (exported or [])
        for header in pre.headers
    ]

def _refuse_shadows(ctx: AnalysisContext, reachable: list):
    """An include with quotes looks beside its file first. No header found that way may hide one that a dep exports."""
    exported = dict(reachable)
    own = [(paths.join(ctx.label.package, header.short_path), header) for header in ctx.attrs.private_headers]
    folders = set([paths.dirname(paths.join(ctx.label.package, file.short_path)) for file in ctx.attrs.srcs + ctx.attrs.headers + ctx.attrs.private_headers if file.is_source])
    for path, header in own + reachable:
        for folder in folders:
            name = path if folder == "" else path.removeprefix(folder + "/")
            if (folder == "" or name != path) and name in exported and exported[name] != header:
                fail("{}: an include of \"{}\" would read {} and not the header of that name that a dependency exports: rename it".format(ctx.label.raw_target(), name, path))

def _declared_impl(ctx: AnalysisContext) -> list[Provider]:
    reachable = _reachable(ctx)
    _refuse_shadows(ctx, reachable)
    own = ctx.attrs.srcs + ctx.attrs.headers + ctx.attrs.private_headers + ctx.attrs._toolchain_headers
    files = dedupe([file for file in own + [header for _, header in reachable] if file.is_source])
    overlay = ctx.actions.write_json("declared.json", {
        "case-sensitive": "true",
        "redirecting-with": "redirect-only",
        "roots": [{"external-contents": "buck-out", "name": "buck-out", "type": "directory-remap"}] +
                 [{"external-contents": file, "name": file, "type": "file"} for file in files],
        "use-external-names": "false",
        "version": 0,
    })
    return [DefaultInfo(default_output = overlay)]

declared_files = rule(
    impl = _declared_impl,
    attrs = {
        "deps": attrs.list(attrs.dep(), default = []),
        "headers": attrs.list(attrs.source(), default = []),
        "private_headers": attrs.list(attrs.source(), default = []),
        "srcs": attrs.list(attrs.source(), default = []),
        # The one header directory of a toolchain that is not in the output tree (wasm32).
        "_toolchain_headers": attrs.list(attrs.source(), default = ["toolchains//:wasm_string.h"]),
    },
)
