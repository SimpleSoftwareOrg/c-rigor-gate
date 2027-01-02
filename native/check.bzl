"""`check`: run a built binary with arguments in an action; its stdout is the output, a non-zero exit fails the build."""

def _check_impl(ctx: AnalysisContext) -> list[Provider]:
    log = ctx.actions.declare_output(ctx.label.name + ".log")
    script = "\n".join(['set -eu', 'out="$1"; shift', '"$@" > "$out"'])
    ctx.actions.run(
        cmd_args("/bin/sh", "-c", script, "run.sh", log.as_output(), ctx.attrs.binary[RunInfo], ctx.attrs.args, hidden = ctx.attrs.data),
        category = "check",
        identifier = ctx.label.name,
    )
    return [DefaultInfo(default_output = log)]

check = rule(
    impl = _check_impl,
    attrs = {
        "args": attrs.list(attrs.arg(), default = []),
        "binary": attrs.dep(providers = [RunInfo]),
        "data": attrs.list(attrs.source(), default = []),
    },
)

def _script_check_impl(ctx: AnalysisContext) -> list[Provider]:
    log = ctx.actions.declare_output(ctx.label.name + ".log")
    programs = ctx.actions.symlinked_dir("programs", {name: dep[DefaultInfo].default_outputs[0] for name, dep in ctx.attrs.programs.items()})
    # A scratch directory of its own, gone however the run ends that a trap can see; only a SIGKILL leaves it behind. A local run (sandbox) makes it
    # under `scratch`, outside the project: Buck2 watches the project, buck-out too (where it points TMPDIR), and a file there whose name it cannot
    # take (a backslash) fails the next build. A run on RE makes it beside its log.
    root = ctx.attrs.scratch if ctx.attrs.sandbox else "-"
    script = "\n".join([
        'set -eu',
        'out="$1"; root="$2"; shift 2',
        '[ "$root" != - ] || root="$(dirname "$out")"',
        'export TMPDIR="$(mktemp -d "$root/script_check.XXXXXX")"',
        'trap \'rm -rf "$TMPDIR"\' EXIT',
        'trap \'exit 2\' HUP INT TERM',
        'code=0',
        '"$@" > "$out" || code=$?',
        '[ "$code" = 0 ] || { cat "$out" >&2; exit 1; }',
    ])
    ctx.actions.run(
        cmd_args("/bin/sh", "-c", script, "run.sh", log.as_output(), root, ctx.attrs.script, programs, ctx.attrs.args, hidden = ctx.attrs.data),
        category = "script_check",
        identifier = ctx.label.name,
        env = {} if ctx.attrs.sandbox else {"REPLAY_REMOTE": "1"},
    )
    return [DefaultInfo(default_output = log)]

_script_check = rule(
    impl = _script_check_impl,
    attrs = {
        "args": attrs.list(attrs.source(), default = []),
        "data": attrs.list(attrs.source(allow_directory = True), default = []),
        "programs": attrs.dict(key = attrs.string(), value = attrs.dep(providers = [RunInfo])),
        "sandbox": attrs.bool(default = False),
        "scratch": attrs.string(default = "/tmp"),
        "script": attrs.source(),
    },
)

# A script of this repository, called with a directory of the programs it tests, and then `args`, which are files.
# sandbox = True: its cases run programs of their own from bin/, which needs a bwrap sandbox (#450). The RE workers make none: they
# allow no user namespaces, on purpose. So such a check runs locally, on the execution platform of toolchains/local/BUCK: on the hosted
# runners and on host builds where bwrap works. The farm's runner image has no bwrap either, so a farm run leaves these targets out the
# same way: //native/... - attrfilter(sandbox, True, //native/...). Every other script_check runs on RE and tells native/tests/replay
# so (REPLAY_REMOTE), which refuses a case with a bin/ of its own there: a check that needs bwrap fails until it says sandbox = True.
# A local run makes its scratch directory under [script_check] scratch of the Buck2 config, /tmp when it is not set.
# [script_check] local = false, in the configuration of a user or a host: nothing of a build runs on this machine. Then these targets fit no platform:
# a pattern leaves them out and says how many, and one that is named is an error. They run on the hosted runners.
def script_check(name, script, programs, args = [], data = [], sandbox = False):
    local = ["toolchains//local:local"] if sandbox else []
    scratch = read_root_config("script_check", "scratch", "/tmp")
    closed = sandbox and read_root_config("script_check", "local", "true") == "false"
    _script_check(
        name = name, script = script, programs = programs, args = args, data = data, sandbox = sandbox, scratch = scratch, exec_compatible_with = local,
        target_compatible_with = ["toolchains//local:local"] if closed else [],
    )
