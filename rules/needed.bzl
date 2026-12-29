"""The audit of what a linked program loads from the machine (docs/toolchain.md, "What may load from the machine").

`needed_audit(ctx, program)` declares `needed.txt`, written by `needed_check.sh` when every NEEDED of `binary` is a glibc library and it has
no RUNPATH; the action fails otherwise. A rule that runs a binary takes the result as a hidden input of its run, so no verdict comes from a
program that loads more, and merges `NEEDED_ATTRS` into its attributes.

`linked` holds the targets that the binary links. Where one of them, or one that it links in turn, declares `system_libs = ["X11"]`, the
binary may also load the four libraries of X11, and the listing names each declaring target. Every file of every
program whose target does not declare `["dl"]` is read, and one that asks for dlopen or another function that opens a library fails the audit
(`dl_check.sh`)."""

load("@prelude//linking:link_info.bzl", "LinkStrategy", "MergedLinkInfo")

NEEDED_ATTRS = {
    "linked": attrs.list(attrs.dep(), default = []),
    "_dl_check": attrs.source(default = "gate//rules:dl_check.sh"),
    "_needed_check": attrs.source(default = "gate//rules:needed_check.sh"),
    "_nm_needed": attrs.exec_dep(default = "toolchains//:llvm-nm", providers = [RunInfo]),
    "_objcopy": attrs.exec_dep(default = "toolchains//:llvm-objcopy", providers = [RunInfo]),
    "_objdump": attrs.exec_dep(default = "toolchains//:llvm-objdump", providers = [RunInfo]),
}

def _x11_targets(linked):
    """The targets of the link closure that put `-lX11` on the link line: only `system_libs = ["X11"]` of rules/c.bzl does."""
    found = {}
    for dep in linked:
        info = dep.get(MergedLinkInfo)
        for infos in info._infos[LinkStrategy("static")].traverse() if info != None else []:
            # Buck2 hands a flag over as a resolved string whose text is quoted, not as a plain string (rules/mutate.bzl).
            if "-lX11" in [str(flag).strip("\"") for flag in infos.default.post_flags]:
                found[str(infos.label.raw_target())] = True
    return sorted(found)

def _flags(infos) -> list:
    return [str(flag).strip("\"") for flag in infos.default.post_flags]

def _files(linkable) -> list:
    if hasattr(linkable, "archive"):
        return [linkable.archive.artifact]
    if hasattr(linkable, "objects"):
        return linkable.objects or []
    fail("a linkable that is neither an archive nor objects: {}".format(linkable))

def _undeclared_dl(program: Dependency, linked) -> list:
    """`TARGET FILE` for each file of a program whose target does not declare `system_libs = ["dl"]`.

    `-ldl` serves the whole link, so a target could call dlopen because another one declares it; and a weak name or a library that is
    named inside an object needs no `-ldl` on the line at all. So this looks at each program, not only at those that declare it."""
    files = {}
    for dep in linked:
        info = dep.get(MergedLinkInfo)
        for infos in info._infos[LinkStrategy("static")].traverse() if info != None else []:
            if "-ldl" in _flags(infos):
                continue
            for linkable in infos.default.linkables:
                for file in _files(linkable):
                    files[file] = str(infos.label.raw_target()) if infos.label != None else "a library without a name"
    objects = program[DefaultInfo].sub_targets["objects"][DefaultInfo].sub_targets
    for name in objects:
        files[objects[name][DefaultInfo].default_outputs[0]] = str(program.label.raw_target())
    return [[target, file] for file, target in files.items()]

def needed_audit(ctx: AnalysisContext, program: Dependency) -> Artifact:
    binary = program[DefaultInfo].default_outputs[0]
    listing = ctx.actions.declare_output("needed.txt")
    readers = []
    undeclared = _undeclared_dl(program, ctx.attrs.linked)
    if undeclared:
        read = ctx.actions.declare_output("dl.txt")
        ctx.actions.run(cmd_args("bash", ctx.attrs._dl_check, ctx.attrs._nm_needed[RunInfo], read.as_output(), undeclared), category = "dl_check")
        readers.append(read)
    command = cmd_args("bash", ctx.attrs._needed_check, ctx.attrs._objdump[RunInfo], ctx.attrs._objcopy[RunInfo], listing.as_output(), "product", binary, ["X11=" + target for target in _x11_targets(ctx.attrs.linked)], hidden = readers)
    ctx.actions.run(command, category = "needed_check")
    return listing

def _needed_product_impl(ctx: AnalysisContext) -> list[Provider]:
    return [DefaultInfo(default_output = needed_audit(ctx, ctx.attrs.binary))]

# `<name>_needed` of a `c_binary` (rules/c.bzl): the program loads nothing from the machine but glibc.
needed_product = rule(
    impl = _needed_product_impl,
    attrs = {"binary": attrs.dep()} | NEEDED_ATTRS,
)
