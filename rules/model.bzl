"""`c_model` runs (docs/model.md): the search over the states of a model is a build action with a declared output.

`<name>_results` holds what the gate's runner (`gate//model:run`) wrote, whatever the verdict, so a failure can be read. It is built
only when there is a verdict: a model that crashes, hangs or ends early gives none, and the action fails. `<name>` is the
same file, built only when the verdict is `proved`: building it runs the model. The limits are constants of the runner."""

load("@gate//rules:ctest.bzl", "sanitizer_env_lines")
load("@gate//rules:needed.bzl", "NEEDED_ATTRS", "needed_audit")

_RUN = "\n".join(
    [
        "set -u",
        'run="$1"; bin="$2"; out="$3"; sym="$4"',
        'sym="$(cd "$(dirname "$sym")" && pwd)/$(basename "$sym")"',
    ] + sanitizer_env_lines() + [
        "rc=0",
        '"$run" --model "$bin" --out "$out" || rc=$?',
        'if [ "$rc" -ne 0 ] && [ "$rc" -ne 1 ]; then echo "model: the runner gave no verdict (status $rc)" >&2; exit 1; fi',
        '[ -s "$out" ] || { echo "model: no result written" >&2; exit 1; }',
    ],
)

# What a failure shows above the result itself: the verdict, the reason and the actions that lead there.
_SHOWN = 's/^.*"reason":"([^"]*)".*"trace":\\[(.*)\\],"verdict":"([a-z]+)"\\}$/model: FAILED: \\3: \\1; the actions:\\2/; s/[",]+/ /g; s/ $//'

# The runner writes the verdict as the last key of one line, and no text of the product stands in the file but names of [a-z0-9_-].
_CHECK = "\n".join(
    [
        "set -u",
        'case "$(cat "$1")" in',
        '  *\',"verdict":"proved"}\') cp "$1" "$2";;',
        "  *) sed -E '" + _SHOWN + "' \"$1\" >&2; cat \"$1\" >&2; exit 1;;",
        "esac",
    ],
)

def _model_results_impl(ctx: AnalysisContext) -> list[Provider]:
    binary = ctx.attrs.binary[DefaultInfo].default_outputs[0]
    needed = needed_audit(ctx, ctx.attrs.binary)
    results = ctx.actions.declare_output("result.json")
    ctx.actions.run(
        cmd_args(
            ["/bin/sh", "-c", _RUN, "run.sh", ctx.attrs._run[DefaultInfo].default_outputs[0], binary, results.as_output(), ctx.attrs._symbolizer[RunInfo]],
            hidden = [needed],
        ),
        category = "model_run",
    )
    return [DefaultInfo(default_output = results, other_outputs = [needed], sub_targets = {"needed": [DefaultInfo(default_output = needed)]})]

model_results = rule(
    impl = _model_results_impl,
    attrs = {
        "binary": attrs.dep(),
        "_run": attrs.dep(default = "gate//model:run"),
        "_symbolizer": attrs.exec_dep(default = "toolchains//:llvm-symbolizer", providers = [RunInfo]),
    } | NEEDED_ATTRS,
)

def _model_check_impl(ctx: AnalysisContext) -> list[Provider]:
    results = ctx.attrs.results[DefaultInfo].default_outputs[0]
    proved = ctx.actions.declare_output("proved.json")
    ctx.actions.run(cmd_args(["/bin/sh", "-c", _CHECK, "check.sh", results, proved.as_output()]), category = "model_check")
    return [
        DefaultInfo(default_output = proved),
        ExternalRunnerTestInfo(type = "custom", command = ["/bin/sh", "-c", _CHECK, "check.sh", results, "/dev/null"], labels = ["c_model"]),
    ]

model_check = rule(impl = _model_check_impl, attrs = {"results": attrs.dep()})
