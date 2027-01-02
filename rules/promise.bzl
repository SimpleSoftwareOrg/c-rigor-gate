"""`c_promise` rules (docs/promise.md): the facts of every promise, and the bounded proof of `prove = True`.

Every `c_promise` preprocesses its promise sources with the mode's own clang and `-DCTEST_PROMISE_PROVE`, and reads
the promise names from that text with the prover's reader. `prove = True` also preprocesses without
`-DCTEST_PROMISE_PROVE` and runs the gate's runner (`gate//promise:run`) with the pinned CBMC
(`toolchains//:cbmc`). It builds for any verdict (`proved`, `violated`, `bounded`, `vacuous`) and fails when the prover
gives no verdict (exit 2). `<name>_proved` builds only when every promise in the file has verdict `proved`."""

load("@prelude//cxx:comp_db.bzl", "CxxCompilationDbInfo")
load("@gate//rules:flavours.bzl", "FLAVOUR_SHELL", "text_words")

PromiseSources = provider(fields = ["prove"])

def _label_package(label):
    if "//" not in label:
        return ""
    body = label.split("//", 1)[1]
    return body.split(":", 1)[0]

def promise_module(package, name, deps):
    """The module that holds the promised functions: the one dep in the package that holds the `promises` directory."""
    parent = package[:-len("/promises")] if package.endswith("/promises") else ""
    matches = []
    for dep in deps:
        label = "//{}:{}".format(package, dep[1:]) if dep.startswith(":") else dep
        if _label_package(label) == parent:
            matches.append(label)
    if len(matches) != 1:
        fail("{}: a c_promise needs exactly one dependency in the package that holds its `promises` directory ({}), the module it promises; write that module's label as the only dependency there (found {})".format(
            package, "//" + parent, len(matches),
        ))
    return matches[0]

def _compile_command(ctx, unit, want):
    """The words of `flavoured` (rules/flavours.bzl) for one source: the flavours and the mode's own compile command."""
    db = unit.get(CxxCompilationDbInfo)
    if db == None:
        fail("{}: {} has no compilation database".format(ctx.label, unit.label))
    command = None
    for src in db.info.values():
        if not src.is_header and src.src.short_path == want:
            command = text_words(db, src)
            break
    if command == None:
        fail("{}: {} does not compile {}".format(ctx.label, unit.label, want))
    return command

def _preprocess_script(otherwise):
    return r"""set -u
out=$1 flavour_dir=${BUCK_SCRATCH_PATH:?}
shift
mkdir -p "$flavour_dir" || exit 1
""" + FLAVOUR_SHELL + "flavoured \"$out\" \"$@\" || " + otherwise + "\n"

_PREPROCESS = _preprocess_script("exit 1")

def _preprocess(out, command):
    return cmd_args("/bin/sh", "-c", _PREPROCESS, "preprocess.sh", out.as_output(), command)

def _preprocess_prove(ctx, unit, want):
    command = _compile_command(ctx, unit, want)
    prove_out = ctx.actions.declare_output(want + ".i")
    ctx.actions.run(_preprocess(prove_out, cmd_args(command, "-DCTEST_PROMISE_PROVE")), category = "promise_preprocess", identifier = want)
    return prove_out

def _preprocess_test(ctx, unit, want):
    command = _compile_command(ctx, unit, want)
    test_out = ctx.actions.declare_output(want + ".test.i")
    ctx.actions.run(_preprocess(test_out, command), category = "promise_preprocess_test", identifier = want)
    return test_out

# The text a grade reads (rules/grade_promises.bzl): the mode's own compile command, so the proof and the library have one text. An empty
# file says that the command failed: the grade then has no text and says so, where a failed action would end it without a result.
_TEXT = _preprocess_script(": > \"$out\"")

def _graded_text(ctx, command, path, kind):
    out = ctx.actions.declare_output("graded/{}/{}.i".format(kind, path))
    ctx.actions.run(cmd_args("/bin/sh", "-c", _TEXT, "text.sh", out.as_output(), command),
                    category = "promise_graded_text", identifier = kind + " " + path)
    return out

def _graded_promises(ctx):
    texts = []
    for src, path in zip(ctx.attrs.srcs, ctx.attrs.sources):
        command = _compile_command(ctx, ctx.attrs.unit, src.short_path)
        texts.append(_graded_text(ctx, cmd_args(command, "-DCTEST_PROMISE_PROVE"), path, "prove"))
        texts.append(_graded_text(ctx, command, path, "test"))
    return [DefaultInfo(default_outputs = texts)]

def _promise_details_impl(ctx: AnalysisContext) -> list[Provider]:
    if len(ctx.attrs.srcs) != len(ctx.attrs.sources):
        fail("{}: promise sources and paths differ".format(ctx.label))
    prove = []
    for src in ctx.attrs.srcs:
        prove.append(_preprocess_prove(ctx, ctx.attrs.unit, src.short_path))
    out = ctx.actions.declare_output("promise.json")
    command = cmd_args(
        ctx.attrs._scan[RunInfo],
        "promise_scan",
        "--module",
        ctx.attrs.module,
        "--proved",
        "true" if ctx.attrs.proved else "false",
        "--unwind",
        str(ctx.attrs.unwind),
        "--out",
        out.as_output(),
    )
    for index in range(len(prove)):
        command.add("--src", prove[index], "--path", ctx.attrs.sources[index])
    ctx.actions.run(command, category = "promise_scan")
    return [DefaultInfo(default_output = out, sub_targets = {"texts": _graded_promises(ctx)}), PromiseSources(prove = prove)]

promise_details = rule(
    impl = _promise_details_impl,
    attrs = {
        "module": attrs.string(),
        "proved": attrs.bool(),
        "sources": attrs.list(attrs.string(), default = []),
        "srcs": attrs.list(attrs.source(), default = []),
        "unit": attrs.dep(),
        "unwind": attrs.int(),
        "_scan": attrs.exec_dep(default = "gate//native:rigor-scan", providers = [RunInfo]),
    },
)

_RUN = "\n".join(
    [
        "set -u",
        'run="$1"; cbmc="$2"; llvm="$3"; input="$4"; test_input="$5"; unwind="$6"; out="$7"; sysroot="$8"',
        "shift 8",
        'cpp="$llvm/bin/clang-19"',
        "rc=0",
        '"$run" --cbmc "$cbmc" --cpp "$cpp" --sysroot "$sysroot" --input "$input" --test-input "$test_input" --unwind "$unwind" --out "$out" "$@" || rc=$?',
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

def _module_sources(ctx):
    """[(path, the mode's own compile command)] of every source of the module and of the libraries it links, sorted by path."""
    found = {}
    for library in ctx.attrs.libraries:
        db = library.get(CxxCompilationDbInfo)
        for unit in db.info.values() if db != None else []:
            if unit.is_header:
                continue
            if library.label.cell != ctx.label.cell:
                fail("{}: no verdict: source of another cell in {}".format(ctx.label, library.label))
            if not unit.src.is_source:
                fail("{}: no verdict: generated source in {}".format(ctx.label, library.label))
            package = library.label.package
            found[(package + "/" if package else "") + unit.src.short_path] = _compile_command(ctx, library, unit.src.short_path)
    return [(path, found[path]) for path in sorted(found.keys())]

def _promise_proof_impl(ctx: AnalysisContext) -> list[Provider]:
    prove = ctx.attrs.details[PromiseSources].prove
    if len(prove) != 1:
        fail("{}: a proof needs one source".format(ctx.label))
    preprocessed = prove[0]
    test_preprocessed = _preprocess_test(ctx, ctx.attrs.unit, ctx.attrs.src)
    result = ctx.actions.declare_output("proof.json")
    source_args = []
    source_outputs = []
    graded = []
    for path, command in _module_sources(ctx):
        graded.append(_graded_text(ctx, command, path, "source"))
        out = ctx.actions.declare_output("sources/{}.i".format(path))
        ctx.actions.run(_preprocess(out, command), category = "promise_source_preprocess", identifier = path)
        source_args.append(cmd_args("--source", out, "--source-path", "/" + path))
        source_outputs.append(out)
    command = cmd_args(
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
        ctx.attrs._sysroot[DefaultInfo].default_outputs[0],
    )
    for item in source_args:
        command.add(item)
    ctx.actions.run(command, category = "promise_proof")
    other = [preprocessed, test_preprocessed] + source_outputs
    texts = [DefaultInfo(default_outputs = graded)]
    return [DefaultInfo(default_output = result, other_outputs = other, sub_targets = {"texts": texts})]

promise_proof = rule(
    impl = _promise_proof_impl,
    attrs = {
        "details": attrs.dep(providers = [PromiseSources]),
        "libraries": attrs.query(),
        "src": attrs.string(),
        "unit": attrs.dep(),
        "unwind": attrs.int(),
        "_cbmc": attrs.exec_dep(default = "toolchains//:cbmc", providers = [RunInfo]),
        "_llvm": attrs.exec_dep(default = "toolchains//:llvm"),
        "_run": attrs.dep(default = "gate//promise:run"),
        "_sysroot": attrs.exec_dep(default = "toolchains//:sysroot"),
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
