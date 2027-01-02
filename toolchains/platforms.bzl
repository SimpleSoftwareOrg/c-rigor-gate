"""Execution and target platforms: linux-x86_64, executed on the RE farm only."""

# Properties that select the farm's Linux x86_64 workers (same routing keys as the other
# repos on this farm). The worker image digest is part of every action digest, so a
# change of image can never reuse cached results from another image.
# `[rbe] worker_pool` names a group of workers on a farm that has several; it belongs in
# the configuration of a host or a user, not of a project. Unset, the property is not sent.
# It is part of the action digests too. A grade has a home of its own and never sees it.
def re_properties(worker_image: str) -> dict[str, str]:
    props = {
        "OSFamily": "linux",
        "cpu_arch": "x86_64",
        "container-image": "",
        "sb-gate": "1",
        "cpu_count": "1",
    }
    if worker_image:
        props["sb.worker_image"] = worker_image
    worker_pool = read_root_config("rbe", "worker_pool", "")
    if worker_pool:
        props["sb.pool"] = worker_pool
    return props

def _exec_platform_impl(ctx: AnalysisContext) -> list[Provider]:
    constraints = {}
    constraints.update(ctx.attrs.cpu_configuration[ConfigurationInfo].constraints)
    constraints.update(ctx.attrs.os_configuration[ConfigurationInfo].constraints)
    cfg = ConfigurationInfo(constraints = constraints, values = {})
    # Read here, not in toolchains/BUCK: that file's sha256 is a verdict input
    # (native/command/verdict_inputs.c), and this switch must not move verdict keys.
    if read_root_config("rbe", "cache_only", "false") == "true":
        # Cache-only mode (.buckconfig.cache-only): hosts with a remote cache but no
        # Execution service (Claude cloud sessions). Every action runs locally, is
        # looked up in the remote Action Cache first, and its result is uploaded. Same
        # label, configuration and RE properties as the farm executor: buck2 puts the
        # properties into the action digest for every executor kind, so lookups find
        # what the farm built.
        executor_config = CommandExecutorConfig(
            local_enabled = True,
            remote_enabled = False,
            remote_cache_enabled = True,
            allow_cache_uploads = True,
            remote_execution_properties = re_properties(ctx.attrs.worker_image),
            remote_execution_use_case = "buck2-default",
        )
    else:
        executor_config = CommandExecutorConfig(
            local_enabled = False,
            remote_enabled = True,
            remote_execution_properties = re_properties(ctx.attrs.worker_image),
            remote_execution_use_case = "buck2-default",
        )
    platform = ExecutionPlatformInfo(
        label = ctx.label.raw_target(),
        configuration = cfg,
        executor_config = executor_config,
    )
    # Where the gate itself is the root (no cell `gate`), toolchains//local:platform comes after this one, for the checks whose cases need a bwrap
    # sandbox (native/check.bzl). A grading tree always has the cell `gate` (native/grade/tree_config.c), so nothing of a grade runs locally.
    platforms = [platform]
    if read_root_config("cells", "gate") == None:
        platforms.append(ctx.attrs.local[ExecutionPlatformInfo])
    return [
        DefaultInfo(),
        platform,
        ExecutionPlatformRegistrationInfo(platforms = platforms),
    ]

exec_platform = rule(
    impl = _exec_platform_impl,
    attrs = {
        "cpu_configuration": attrs.dep(providers = [ConfigurationInfo]),
        "local": attrs.dep(providers = [ExecutionPlatformInfo], default = "toolchains//local:platform"),
        "os_configuration": attrs.dep(providers = [ConfigurationInfo]),
        "worker_image": attrs.string(default = ""),
    },
)

def _local_platform_impl(ctx: AnalysisContext) -> list[Provider]:
    constraints = {}
    for dep in ctx.attrs.constraints:
        constraints.update(dep[ConfigurationInfo].constraints)
    platform = ExecutionPlatformInfo(
        label = ctx.label.raw_target(),
        configuration = ConfigurationInfo(constraints = constraints, values = {}),
        executor_config = CommandExecutorConfig(local_enabled = True, remote_enabled = False),
    )
    return [DefaultInfo(), platform]

# Runs every action on the host of the build, with no cache: only for targets that ask for its constraint (toolchains/local/BUCK).
local_platform = rule(
    impl = _local_platform_impl,
    attrs = {"constraints": attrs.list(attrs.dep(providers = [ConfigurationInfo]))},
)

def _target_platform_impl(ctx: AnalysisContext) -> list[Provider]:
    constraints = {}
    constraints.update(ctx.attrs.cpu_configuration[ConfigurationInfo].constraints)
    constraints.update(ctx.attrs.os_configuration[ConfigurationInfo].constraints)
    constraints.update(ctx.attrs.mode[ConfigurationInfo].constraints)
    cfg = ConfigurationInfo(constraints = constraints, values = {})
    return [
        DefaultInfo(),
        PlatformInfo(label = str(ctx.label.raw_target()), configuration = cfg),
    ]

target_platform = rule(
    impl = _target_platform_impl,
    attrs = {
        "cpu_configuration": attrs.dep(providers = [ConfigurationInfo]),
        "os_configuration": attrs.dep(providers = [ConfigurationInfo]),
        "mode": attrs.dep(providers = [ConfigurationInfo]),
    },
)
