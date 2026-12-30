"""`c_shared` support (docs/toolchain.md "One part as a shared object"): one shared object from the closure of `c_library` targets.

The objects are those of the static build with `-fPIC`: same flags, same warnings. The link takes no library and no start file, shows the one
named symbol. Seven small functions of the C library come from the gate's toolchains/shared/text.c, as far as the file uses them. Then
`shared_check.sh` refuses the file unless it needs no library, asks for nothing but the four memory functions, brings no other function of the
C library, holds no writable data, runs nothing when it is loaded and stays below its size. Only then is it stripped and its SHA-256
written beside it.
"""

load("@prelude//cxx:cxx_toolchain_types.bzl", "CxxToolchainInfo")
load("@prelude//linking:link_info.bzl", "LinkStrategy", "MergedLinkInfo")

def _files(label: Label, linkable) -> list:
    if hasattr(linkable, "archive"):
        return [linkable.archive.artifact]
    if hasattr(linkable, "objects"):
        return linkable.objects or []
    fail("{}: a dep brings a linkable that is neither an archive nor objects: {}".format(label, linkable))

def _closure(label: Label, deps: list[Dependency]) -> list:
    """The position-independent archives and objects of the deps' whole link closure, each once."""
    found = {}
    for dep in deps:
        info = dep.get(MergedLinkInfo)
        if info == None:
            fail("{}: dep {} is not a c_library (no link info)".format(label, dep.label))
        for infos in info._infos[LinkStrategy("static_pic")].traverse():
            link = infos.default
            if link.pre_flags or link.post_flags:
                fail("{}: dep {} links system libraries or flags ({}); a shared object links none".format(label, dep.label, [str(flag) for flag in link.pre_flags + link.post_flags]))
            for linkable in link.linkables:
                for file in _files(label, linkable):
                    found[file] = True
    return found.keys()

def _text(ctx: AnalysisContext) -> Artifact:
    """toolchains/shared/text.c with the flags of a library in this mode. Hidden, a section for each function, and -ffreestanding, or clang could
    turn a loop there into a call of the function it is in."""
    compiler = ctx.attrs._toolchain[CxxToolchainInfo].c_compiler_info
    made = ctx.actions.declare_output("text.o")
    ctx.actions.run(
        cmd_args(compiler.compiler, compiler.compiler_flags, ctx.attrs.compile_flags, "-ffreestanding", "-fPIC", "-fvisibility=hidden", "-ffunction-sections", "-c", ctx.attrs._text, "-o", made.as_output()),
        category = "shared_compile",
    )
    return made

def _shared_object_impl(ctx: AnalysisContext) -> list[Provider]:
    symbol = ctx.attrs.symbol
    script = ctx.actions.write("only.map", ["{", "  global: " + symbol + ";", "  local: *;", "};"])
    linked = ctx.actions.declare_output("linked.so")
    inputs = _closure(ctx.label, ctx.attrs.deps)
    text = _text(ctx)
    ctx.actions.run(
        cmd_args(
            ctx.attrs._toolchain[CxxToolchainInfo].linker_info.linker,
            "-shared",
            "-nostdlib",
            cmd_args(script, format = "-Wl,--version-script={}"),
            "-Wl,--undefined=" + symbol,
            "-Wl,-z,relro,-z,now,-z,noexecstack,--gc-sections,--build-id=none,--hash-style=gnu",
            "-o",
            linked.as_output(),
            inputs,
            # Taken like a member of an archive, when something asks for it: a function that a dep brings itself stays, and the check names it.
            "-Wl,--start-lib",
            text,
            "-Wl,--end-lib",
        ),
        category = "shared_link",
    )
    out = ctx.actions.declare_output(ctx.attrs.out)
    digest = ctx.actions.declare_output(ctx.attrs.out + ".sha256")
    ctx.actions.run(
        cmd_args("bash", ctx.attrs._check, ctx.attrs._objdump[RunInfo], ctx.attrs._nm[RunInfo], ctx.attrs._strip[RunInfo], ctx.attrs.kind, symbol, str(ctx.attrs.max_bytes), linked, out.as_output(), digest.as_output(), ctx.attrs._libc[DefaultInfo].default_outputs[0], inputs),
        category = "shared_check",
    )
    return [DefaultInfo(default_output = out, sub_targets = {
        "sha256": [DefaultInfo(default_output = digest)],
        "linked": [DefaultInfo(default_output = linked)],  # with its names and not yet checked: to read its code, never to load it
        "text": [DefaultInfo(default_output = text)],
    })]

shared_object = rule(
    impl = _shared_object_impl,
    attrs = {
        "compile_flags": attrs.list(attrs.string()),
        "deps": attrs.list(attrs.dep()),
        "kind": attrs.string(),
        "max_bytes": attrs.int(),
        "out": attrs.string(),
        "symbol": attrs.string(),
        "_check": attrs.source(default = "gate//rules:shared_check.sh"),
        "_libc": attrs.dep(default = "toolchains//:libc_symbols"),
        "_nm": attrs.exec_dep(default = "toolchains//:llvm-nm", providers = [RunInfo]),
        "_objdump": attrs.exec_dep(default = "toolchains//:llvm-objdump", providers = [RunInfo]),
        "_strip": attrs.exec_dep(default = "toolchains//:llvm-strip", providers = [RunInfo]),
        "_text": attrs.source(default = "toolchains//:shared_text.c"),
        "_toolchain": attrs.toolchain_dep(default = "toolchains//:cxx", providers = [CxxToolchainInfo]),
    },
)
