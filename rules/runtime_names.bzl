"""`gate//rules:runtime_names`: every name that belongs to the runtimes of a program, one per line, sorted. A product defines none of them
(`symbol-collision`, docs/product-checks.md).

Nobody writes this list down. An empty program is linked in each mode that runs on the build farm, with the link flags of that mode, and the linker
names the files that it read: the start files, the shared libraries, the archives that a link takes in silently, and the runtimes of the sanitizers,
of the fuzzer and of the coverage. Every name that one of them defines is in the list (`runtime_names.sh`), and so are the names of the pinned
glibc's other libraries and of the gate's own test libraries. So a new toolchain or a new link flag makes a new list."""

# The empty programs. The fuzzer brings its own `main` and wants the entry of a harness; every other program brings `main`.
_MAIN = "int main(void)\n{\n    return 0;\n}\n"
_HARNESS = "int LLVMFuzzerTestOneInput(const unsigned char *data, unsigned long size);\n" + \
           "int LLVMFuzzerTestOneInput(const unsigned char *data, unsigned long size)\n{\n    return data == 0 && size == 1;\n}\n"

def _runtime_names_impl(ctx: AnalysisContext) -> list[Provider]:
    links = []
    for mode, flags in ctx.attrs.links.items():
        source = ctx.actions.write(mode + ".c", _HARNESS if mode == "fuzz" else _MAIN)
        program = ctx.actions.declare_output(mode + ".o")
        ctx.actions.run(cmd_args(ctx.attrs._cc[RunInfo], "-std=c17", "-c", source, "-o", program.as_output()), category = "runtime_compile", identifier = mode)
        read = ctx.actions.declare_output(mode + ".d")
        linked = ctx.actions.declare_output(mode)
        ctx.actions.run(
            cmd_args(ctx.attrs._ld[RunInfo], program, flags, cmd_args(read.as_output(), format = "-Wl,--dependency-file={}"), "-o", linked.as_output()),
            category = "runtime_link",
            identifier = mode,
        )
        links += [program, read]
    names = ctx.actions.declare_output("runtime.names")
    work = ctx.actions.declare_output("work", dir = True)
    archives = [library[DefaultInfo].default_outputs[0] for library in ctx.attrs.libraries]
    ctx.actions.run(
        cmd_args(
            ["/bin/sh", ctx.attrs._script, ctx.attrs._nm[RunInfo], names.as_output(), work.as_output()],
            [ctx.attrs._glibc[DefaultInfo].default_outputs[0], str(len(ctx.attrs.links))],
            links,
            archives,
            # The files that the links read are named in `links` only.
            hidden = [ctx.attrs._ld[RunInfo]],
        ),
        category = "runtime_names",
    )
    return [DefaultInfo(default_output = names)]

runtime_names = rule(
    impl = _runtime_names_impl,
    attrs = {
        "libraries": attrs.list(attrs.dep()),
        "links": attrs.dict(attrs.string(), attrs.list(attrs.string())),
        "_cc": attrs.exec_dep(default = "toolchains//:cc", providers = [RunInfo]),
        "_glibc": attrs.dep(default = "toolchains//:libc_symbols"),
        "_ld": attrs.exec_dep(default = "toolchains//:ld", providers = [RunInfo]),
        "_nm": attrs.exec_dep(default = "toolchains//:llvm-nm", providers = [RunInfo]),
        "_script": attrs.source(default = "gate//rules:runtime_names.sh"),
    },
)
