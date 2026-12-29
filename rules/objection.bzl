"""One input of an objection, run under the gate's isolate runner on a worker."""

_SCRIPT = "\n".join([
    "set -u",
    'mkdir -p "$BUCK_SCRATCH_PATH/objection" || exit 2',
    '"$1" "$2" "$BUCK_SCRATCH_PATH/objection" "$3" 120000 "$4"',
])

def _objection_run_impl(ctx: AnalysisContext) -> list[Provider]:
    token = ctx.actions.declare_output("token.txt")
    runner = ctx.attrs._runner[DefaultInfo].default_outputs[0]
    wrapper = ctx.attrs.wrapper[DefaultInfo].default_outputs[0]
    command = cmd_args(
        "/bin/sh", "-c", _SCRIPT, "objection",
        runner, token.as_output(), ctx.attrs.nonce, wrapper,
        hidden = [runner, wrapper],
    )
    ctx.actions.run(command, category = "objection_run")
    return [DefaultInfo(default_output = token)]

objection_run = rule(
    impl = _objection_run_impl,
    attrs = {
        "wrapper": attrs.dep(),
        "nonce": attrs.string(),
        "_runner": attrs.exec_dep(default = "gate//native:objection_runner", providers = [RunInfo]),
    },
)
