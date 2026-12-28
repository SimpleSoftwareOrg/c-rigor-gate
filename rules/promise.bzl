"""`c_promise` bounded proof rules (docs/promise.md): a build action patterned after `rules/model.bzl`.

`<name>_proof` preprocesses the promise source twice with the mode's own clang (with `-DCTEST_PROMISE_PROVE -E` and with
`-E`) and runs the gate's runner (`gate//promise:run`) with the pinned CBMC (`toolchains//:cbmc`). It builds for any
verdict (`proved`, `violated`, `bounded`, `vacuous`) and fails when the prover gives no verdict (exit 2). `<name>_proved`
builds only when every promise in the file has verdict `proved`."""

load("@prelude//cxx:comp_db.bzl", "CxxCompilationDbInfo")

_RUN = "\n".join(
    [
        "set -u",
        'run="$1"; cbmc="$2"; llvm="$3"; input="$4"; test_input="$5"; unwind="$6"; out="$7"',
        'cpp="$llvm/bin/clang-19"',
        "rc=0",
        '"$run" --cbmc "$cbmc" --cpp "$cpp" --input "$input" --test-input "$test_input" --unwind "$unwind" --out "$out" || rc=$?',
        'if [ "$rc" -ne 0 ] && [ "$rc" -ne 1 ]; then echo "promise: the prover gave no verdict (status $rc)" >&2; exit 1; fi',
        '[ -s "$out" ] || { echo "promise: no result written" >&2; exit 1; }',
    ],
)

_CHECK = "\n".join(
    [
        "set -u",
        'case "$(cat "$1")" in',
        '  *\',"verdict":"proved"}\') cp "$1" "$2";;',
        '  *) echo "promise: FAILED: not proved" >&2; cat "$1" >&2; exit 1;;',
        "esac",
    ],
)

def _preprocess(ctx: AnalysisContext) -> tuple:
    db = ctx.attrs.unit.get(CxxCompilationDbInfo)
    if db == None:
        fail("{}: {} has no compilation database".format(ctx.label, ctx.attrs.unit.label))
    want = ctx.attrs.src
    command = None
    for src in db.info.values():
        if not src.is_header and src.src.short_path == want:
            command = cmd_args(src.cxx_compile_cmd.base_compile_cmd, src.cxx_compile_cmd.argsfile.cmd_form, src.args)
            break
    if command == None:
        fail("{}: {} does not compile {}".format(ctx.label, ctx.attrs.unit.label, want))
    prove_out = ctx.actions.declare_output(want + ".i")
    test_out = ctx.actions.declare_output(want + ".test.i")
    ctx.actions.run(cmd_args(command, "-DCTEST_PROMISE_PROVE", "-E", "-o", prove_out.as_output()), category = "promise_preprocess", identifier = want)
    ctx.actions.run(cmd_args(command, "-E", "-o", test_out.as_output()), category = "promise_preprocess_test", identifier = want)
    return (prove_out, test_out)

def _promise_proof_impl(ctx: AnalysisContext) -> list[Provider]:
    preprocessed, test_preprocessed = _preprocess(ctx)
    result = ctx.actions.declare_output("proof.json")
    ctx.actions.run(
        cmd_args(
            "/bin/sh",
            "-c",
            _RUN,
            "run.sh",
            ctx.attrs._run[DefaultInfo].default_outputs[0],
            ctx.attrs._cbmc[RunInfo],
            ctx.attrs._llvm[DefaultInfo].default_outputs[0],
            preprocessed,
            test_preprocessed,
            str(ctx.attrs.unwind),
            result.as_output(),
        ),
        category = "promise_proof",
    )
    return [DefaultInfo(default_output = result, other_outputs = [preprocessed, test_preprocessed])]

promise_proof = rule(
    impl = _promise_proof_impl,
    attrs = {
        "src": attrs.string(),
        "unit": attrs.dep(),
        "unwind": attrs.int(),
        "_cbmc": attrs.exec_dep(default = "toolchains//:cbmc", providers = [RunInfo]),
        "_llvm": attrs.exec_dep(default = "toolchains//:llvm"),
        "_run": attrs.dep(default = "gate//promise:run"),
    },
)

def _promise_proved_impl(ctx: AnalysisContext) -> list[Provider]:
    proof = ctx.attrs.proof[DefaultInfo].default_outputs[0]
    proved = ctx.actions.declare_output("proved.json")
    ctx.actions.run(cmd_args(["/bin/sh", "-c", _CHECK, "check.sh", proof, proved.as_output()]), category = "promise_proved")
    return [
        DefaultInfo(default_output = proved),
        ExternalRunnerTestInfo(type = "custom", command = ["/bin/sh", "-c", _CHECK, "check.sh", proof, "/dev/null"], labels = ["c_promise"]),
    ]

promise_proved = rule(impl = _promise_proved_impl, attrs = {"proof": attrs.dep()})
