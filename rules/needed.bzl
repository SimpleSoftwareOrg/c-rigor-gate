"""The audit of what a linked program loads from the machine: `needed_audit(ctx, binary)` declares `needed.txt`, written by
toolchains/needed_check.sh when every NEEDED of `binary` is a glibc library and it has no RUNPATH; the action fails otherwise. A rule that
runs a binary takes the result as a hidden input of its run, so no verdict comes from a program that loads more."""

NEEDED_ATTRS = {
    "_needed_check": attrs.source(default = "toolchains//:needed_check.sh"),
    "_objcopy": attrs.exec_dep(default = "toolchains//:llvm-objcopy", providers = [RunInfo]),
    "_objdump": attrs.exec_dep(default = "toolchains//:llvm-objdump", providers = [RunInfo]),
}

def needed_audit(ctx: AnalysisContext, binary: Artifact) -> Artifact:
    listing = ctx.actions.declare_output("needed.txt")
    command = cmd_args("bash", ctx.attrs._needed_check, ctx.attrs._objdump[RunInfo], ctx.attrs._objcopy[RunInfo], listing.as_output(), "product", binary)
    ctx.actions.run(command, category = "needed_check")
    return listing

def _needed_product_impl(ctx: AnalysisContext) -> list[Provider]:
    return [DefaultInfo(default_output = needed_audit(ctx, ctx.attrs.binary[DefaultInfo].default_outputs[0]))]

# `<name>_needed` of a `c_binary` (rules/c.bzl): the program loads nothing from the machine but glibc.
needed_product = rule(
    impl = _needed_product_impl,
    attrs = {"binary": attrs.dep()} | NEEDED_ATTRS,
)
