"""Fetch an archive by sha256 and extract only the listed members, remotely.

`http_archive` extracts the whole archive; the LLVM release is 2 GB compressed and 7 GB
unpacked. Every action that consumed it would be tied to that tree. This rule downloads
the archive (checked against `sha256`, so a changed upstream file fails the build) and
runs `tar` on the RE farm to unpack only `members`, so the artifact is the small subset
the toolchain actually uses. A pattern that matches nothing fails the build.

`overlay_url` is a second sha256-pinned archive (a tar.xz, or a Debian package whose data.tar.xz `deb_data.sh` takes out) that the same
action unpacks over the tree, only its `overlay_members` (exact names). The sysroot takes libgcc_eh.a of its gcc 10 that way. The llvm tree takes the run-time libraries of its tools that way (tools/llvm-libs on the gate's main): `lib/` beside `bin/`, where the tools'
RUNPATH `$ORIGIN/../lib` finds them. `TreeLibs` names those files, so that every action that runs a tool of the tree has them as inputs.
"""

TreeLibs = provider(fields = {"libs": list[Artifact]})

def tree_libs(dep: Dependency) -> list[Artifact]:
    """The overlay files of a fetched tree (`TreeLibs`), none for a tree without an overlay."""
    return dep[TreeLibs].libs if TreeLibs in dep else []

def _overlay(ctx: AnalysisContext, out: Artifact):
    """The command that unpacks the overlay over the tree, and its inputs; nothing without an overlay."""
    if ctx.attrs.overlay_url == None:
        return [], []
    if len(ctx.attrs.overlay_members) == 0:
        fail("{}: an overlay needs `overlay_members`".format(ctx.label))
    archive = ctx.actions.declare_output("overlay")
    ctx.actions.download_file(archive.as_output(), ctx.attrs.overlay_url, sha256 = ctx.attrs.overlay_sha256, size_bytes = ctx.attrs.overlay_size_bytes)
    if ctx.attrs.overlay_url.endswith(".deb"):
        package = archive
        archive = ctx.actions.declare_output("overlay.tar.xz")
        ctx.actions.run(cmd_args("bash", ctx.attrs.deb_data, package, archive.as_output()), category = "deb_data", identifier = ctx.label.name)
    names, _ = ctx.actions.write("overlay_members.txt", ctx.attrs.overlay_members, allow_args = True)
    command = cmd_args(["tar", "-xJf", archive, "-C", out.as_output(), "--keep-old-files", "--no-wildcards", "-T", names], delimiter = " ")
    return [command], [archive, names]

def _fetched_tree_impl(ctx: AnalysisContext) -> list[Provider]:
    archive = ctx.actions.declare_output("archive.tar.xz")
    ctx.actions.download_file(
        archive.as_output(),
        ctx.attrs.url,
        sha256 = ctx.attrs.sha256,
        size_bytes = ctx.attrs.size_bytes,
    )

    members, _ = ctx.actions.write("members.txt", ctx.attrs.members, allow_args = True)
    out = ctx.actions.declare_output("tree", dir = True)
    strip = ["--strip-components=" + str(ctx.attrs.strip_components)] if ctx.attrs.strip_components else []
    overlay, overlay_inputs = _overlay(ctx, out)
    script = cmd_args(
        "set -eu",
        cmd_args(out.as_output(), format = "mkdir -p {}"),
        cmd_args(
            ["tar", "-xJf", archive, "-C", out.as_output(), "--wildcards", "--no-wildcards-match-slash", "-T", members] + strip,
            delimiter = " ",
        ),
        overlay,
        delimiter = "\n",
    )
    ctx.actions.run(
        cmd_args(["/bin/sh", "-c", script], hidden = [archive, members, out.as_output()] + overlay_inputs),
        category = "fetched_tree",
        identifier = ctx.label.name,
    )
    if not overlay:
        return [DefaultInfo(default_output = out)]
    return [DefaultInfo(default_output = out), TreeLibs(libs = [out.project(member.removeprefix("./")) for member in ctx.attrs.overlay_members])]

fetched_tree = rule(
    impl = _fetched_tree_impl,
    attrs = {
        "members": attrs.list(attrs.string()),
        "overlay_members": attrs.list(attrs.string(), default = []),
        "overlay_sha256": attrs.string(default = ""),
        "overlay_size_bytes": attrs.int(default = 0),
        "overlay_url": attrs.option(attrs.string(), default = None),
        "sha256": attrs.string(),
        "size_bytes": attrs.int(),
        "strip_components": attrs.int(default = 0),
        "url": attrs.string(),
        "deb_data": attrs.option(attrs.source(), default = None),
    },
)

# ---------------------------------------------------------------------------
# Verified reuse (T030). `--uncached` grades pass --no-remote-cache, which would re-run the
# 120 s `tar` of `fetched_tree`. Instead the grader first builds `tree_ref` (cache allowed: the
# tree may come from the action cache) and then, in the SAME Buck2 daemon, `verified_tree` with
# --no-remote-cache: that action hashes every byte of the tree against the checked-in manifest
# on a worker, uncached, so a planted cache entry fails the grade. See docs/toolchain.md.
# ---------------------------------------------------------------------------

def _tree_ref_impl(ctx: AnalysisContext) -> list[Provider]:
    return [DefaultInfo(default_output = ctx.attrs.tree[DefaultInfo].default_outputs[0])]

tree_ref = rule(
    impl = _tree_ref_impl,
    attrs = {"tree": attrs.exec_dep()},
)

def _verified_tree_impl(ctx: AnalysisContext) -> list[Provider]:
    tree = ctx.attrs.tree[DefaultInfo].default_outputs[0]
    out = ctx.actions.declare_output("verified.txt")
    ctx.actions.run(
        cmd_args(["python3", "-I", ctx.attrs.script, "verify", tree, ctx.attrs.manifest, out.as_output()]),
        category = "verify_tree",
        identifier = ctx.label.name,
    )
    return [DefaultInfo(default_output = out)]

def _needed_tree_impl(ctx: AnalysisContext) -> list[Provider]:
    tree = ctx.attrs.tree[DefaultInfo].default_outputs[0]
    listing = ctx.actions.declare_output("needed.txt")
    command = cmd_args("bash", ctx.attrs.script, ctx.attrs._objdump[RunInfo], ctx.attrs._objcopy[RunInfo], listing.as_output(), "tree", tree)
    ctx.actions.run(command, category = "needed_check", identifier = ctx.label.name)
    return [DefaultInfo(default_output = listing)]

# `<tree>_needed`: every ELF file of the tree loads nothing from the machine but glibc; any other library it needs is a file of the tree
# that its own RUNPATH ($ORIGIN only) names (needed_check.sh).
needed_tree = rule(
    impl = _needed_tree_impl,
    attrs = {
        "script": attrs.source(),
        "tree": attrs.exec_dep(),
        "_objcopy": attrs.exec_dep(default = "toolchains//:llvm-objcopy", providers = [RunInfo]),
        "_objdump": attrs.exec_dep(default = "toolchains//:llvm-objdump", providers = [RunInfo]),
    },
)

verified_tree = rule(
    impl = _verified_tree_impl,
    attrs = {
        "manifest": attrs.source(),
        "script": attrs.source(),
        "tree": attrs.exec_dep(),
    },
)
