"""The audit of what a linked program loads from the machine (docs/toolchain.md, "What may load from the machine").

`needed_audit(ctx, binary)` declares `needed.txt`, written by `needed_check.sh` when every NEEDED of `binary` is a glibc library and it has
no RUNPATH; the action fails otherwise. A rule that runs a binary takes the result as a hidden input of its run, so no verdict comes from a
program that loads more, and merges `NEEDED_ATTRS` into its attributes.

`linked` holds the targets that the binary links. Where one of them, or one that it links in turn, declares `system_libs = ["X11"]`, the
binary may also load the four libraries of X11, and the listing names each declaring target."""

load("@prelude//linking:link_info.bzl", "LinkStrategy", "MergedLinkInfo")

NEEDED_ATTRS = {
    "linked": attrs.list(attrs.dep(), default = []),
    "_needed_check": attrs.source(default = "gate//rules:needed_check.sh"),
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

def needed_audit(ctx: AnalysisContext, binary: Artifact) -> Artifact:
    listing = ctx.actions.declare_output("needed.txt")
    command = cmd_args("bash", ctx.attrs._needed_check, ctx.attrs._objdump[RunInfo], ctx.attrs._objcopy[RunInfo], listing.as_output(), "product", binary, ["X11=" + target for target in _x11_targets(ctx.attrs.linked)])
    ctx.actions.run(command, category = "needed_check")
    return listing

def _needed_product_impl(ctx: AnalysisContext) -> list[Provider]:
    return [DefaultInfo(default_output = needed_audit(ctx, ctx.attrs.binary[DefaultInfo].default_outputs[0]))]

# `<name>_needed` of a `c_binary` (rules/c.bzl): the program loads nothing from the machine but glibc.
needed_product = rule(
    impl = _needed_product_impl,
    attrs = {"binary": attrs.dep()} | NEEDED_ATTRS,
)
