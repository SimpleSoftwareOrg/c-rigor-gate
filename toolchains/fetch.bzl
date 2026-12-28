"""Fetch an archive by sha256 and unpack only the listed members, remotely.

`http_archive` extracts the whole archive; the LLVM release is 2 GB compressed and 7 GB unpacked. Every action that consumed
it would be tied to that tree. These rules download the archive (checked against `sha256`, so a changed upstream file fails the
build) and unpack only `members` on the RE farm, so the artifact is the small subset the toolchain actually uses. The same action
(`unpack.sh`) then compares the tree with its checked-in `manifest`: every name, directory, link, mode and byte. `unzip` and `tar`
accept names and links that a hostile archive could hold, and no other action ever sees a tree that was not compared.

`prefetched` is a tar of the tree that GitHub's cache restored (toolchains/prefetched/NAME.tar, written by main's toolchain job;
docs/toolchain.md, "Restored trees"). The same action unpacks it instead of the archive and compares it with the same manifest, so a
restored tree enters the build only once it is compared, and a changed byte fails as a changed archive does.

`[manifest]` is what the manifest should be. `gen_manifests.sh` builds it.

`overlay` is a second sha256-pinned archive (a tar.xz or a Debian package) that the same action unpacks over the tree, only its
`overlay_members` (exact names), so its files are members of the tree and of its manifest. The llvm tree takes the run-time libraries of its
tools that way (tools/llvm-libs, docs/toolchain.md, "Run-time libraries of the pinned tools"): `lib/` beside `bin/`, where the tools' RUNPATH
`$ORIGIN/../lib` finds them. The sysroot takes `libgcc_eh.a` of its own gcc 10 (docs/toolchain.md, "Static unwinder of the san and fuzz modes").
The tree's `TreeLibs` names those files, so that every action that runs a tool of the tree has them as inputs.
"""

TreeLibs = provider(fields = {"libs": list[Artifact]})

def tree_libs(dep: Dependency) -> list[Artifact]:
    """The overlay files of a fetched tree (`TreeLibs`), none for a tree without an overlay."""
    return dep[TreeLibs].libs if TreeLibs in dep else []

def _unpack(ctx: AnalysisContext, archive: Artifact, kind: str, strip: int, overlay = []) -> list[Provider]:
    def command(tree, manifest):
        return cmd_args("bash", ctx.attrs.unpack, ctx.attrs.tree_manifest, archive, tree, manifest, kind, str(strip), members, overlay)

    if len(ctx.attrs.members) == 0:
        fail("{}: `members` must be a non-empty list".format(ctx.label))
    members = ctx.actions.write("members.txt", "".join([member + "\n" for member in ctx.attrs.members]))
    out = ctx.actions.declare_output("tree", dir = True)
    if ctx.attrs.prefetched != None:
        restored = cmd_args("bash", ctx.attrs.unpack, ctx.attrs.tree_manifest, ctx.attrs.prefetched, out.as_output(), ctx.attrs.manifest,
                            "restored", "0", members)
        ctx.actions.run(restored, category = "restored_tree", identifier = ctx.label.name)
    else:
        ctx.actions.run(command(out.as_output(), ctx.attrs.manifest), category = "fetched_tree", identifier = ctx.label.name)
    written = ctx.actions.declare_output("manifest")
    ctx.actions.run(command("-", written.as_output()), category = "tree_manifest", identifier = ctx.label.name)
    default = DefaultInfo(default_output = out, sub_targets = {"manifest": [DefaultInfo(default_output = written)]})
    if not overlay:
        return [default]
    return [default, TreeLibs(libs = [out.project(member.removeprefix("./")) for member in ctx.attrs.overlay_members])]

def _download(ctx: AnalysisContext, name: str) -> Artifact:
    archive = ctx.actions.declare_output(name)
    ctx.actions.download_file(archive.as_output(), ctx.attrs.url, sha256 = ctx.attrs.sha256, size_bytes = ctx.attrs.size_bytes)
    return archive

_ATTRS = {
    "manifest": attrs.source(),
    "prefetched": attrs.option(attrs.source(), default = None),
    "members": attrs.list(attrs.string()),
    "sha256": attrs.string(),
    "size_bytes": attrs.int(),
    "url": attrs.string(),
    "tree_manifest": attrs.source(),
    "unpack": attrs.source(),
}

def _overlay(ctx: AnalysisContext) -> list:
    if ctx.attrs.overlay_url == None:
        return []
    if len(ctx.attrs.overlay_members) == 0:
        fail("{}: an overlay needs `overlay_members`".format(ctx.label))
    archive = ctx.actions.declare_output("overlay")
    ctx.actions.download_file(archive.as_output(), ctx.attrs.overlay_url, sha256 = ctx.attrs.overlay_sha256, size_bytes = ctx.attrs.overlay_size_bytes)
    names = ctx.actions.write("overlay_members.txt", "".join([member + "\n" for member in ctx.attrs.overlay_members]))
    return [archive, names]

def _fetched_tree_impl(ctx: AnalysisContext) -> list[Provider]:
    if ctx.attrs.deb:
        archive = _download(ctx, "archive.deb")
        return _unpack(ctx, archive, "deb", ctx.attrs.strip_components, _overlay(ctx))
    archive = _download(ctx, "archive.tar.gz" if ctx.attrs.gzip else "archive.tar.xz")
    return _unpack(ctx, archive, "tar", ctx.attrs.strip_components, _overlay(ctx))

# A member that names a directory means all it holds. `*` stays inside one directory.
fetched_tree = rule(
    impl = _fetched_tree_impl,
    attrs = _ATTRS | {
        "deb": attrs.bool(default = False),     # a Debian .deb package (data.tar.* inside an ar archive)
        "gzip": attrs.bool(default = False),    # a .tar.gz (the JDK); the default is the .tar.xz of LLVM and the sysroot
        "overlay_members": attrs.list(attrs.string(), default = []),
        "overlay_sha256": attrs.string(default = ""),
        "overlay_size_bytes": attrs.int(default = 0),
        "overlay_url": attrs.option(attrs.string(), default = None),
        "strip_components": attrs.int(default = 0),
    },
)

def _fetched_zip_tree_impl(ctx: AnalysisContext) -> list[Provider]:
    return _unpack(ctx, _download(ctx, "archive.zip"), "zip", 0)

# A zip archive (the Android NDK ships as one). A directory with all it holds is `dir/**`. `*` stays inside one directory.
fetched_zip_tree = rule(
    impl = _fetched_zip_tree_impl,
    attrs = _ATTRS,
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
        cmd_args("bash", ctx.attrs.tree_manifest, tree, ctx.attrs.manifest, out.as_output()),
        category = "verify_tree",
        identifier = ctx.label.name,
    )
    return [DefaultInfo(default_output = out)]

def _needed_tree_impl(ctx: AnalysisContext) -> list[Provider]:
    tree = ctx.attrs.tree[DefaultInfo].default_outputs[0]
    listing = ctx.actions.declare_output("needed.txt")
    command = cmd_args("bash", ctx.attrs._needed_check, ctx.attrs._objdump[RunInfo], ctx.attrs._objcopy[RunInfo], listing.as_output(), "tree", tree)
    ctx.actions.run(command, category = "needed_check", identifier = ctx.label.name)
    return [DefaultInfo(default_output = listing)]

# `<tree>_needed`: every ELF file of the tree loads nothing from the machine but glibc; any other library it needs is a file of the tree
# that its own RUNPATH ($ORIGIN only) names (rules/needed_check.sh, docs/toolchain.md "What may load from the machine").
needed_tree = rule(
    impl = _needed_tree_impl,
    attrs = {
        "tree": attrs.exec_dep(),
        "_needed_check": attrs.source(default = "gate//rules:needed_check.sh"),
        "_objcopy": attrs.exec_dep(default = "toolchains//:llvm-objcopy", providers = [RunInfo]),
        "_objdump": attrs.exec_dep(default = "toolchains//:llvm-objdump", providers = [RunInfo]),
    },
)

verified_tree = rule(
    impl = _verified_tree_impl,
    attrs = {
        "manifest": attrs.source(),
        "tree": attrs.exec_dep(),
        "tree_manifest": attrs.source(),
    },
)
