"""The constants of a module's own text, as the file a test binary takes with `--constants` (docs/ctest.md, "Property tests").

A property test draws them besides its fixed cases, so a branch that only one named value takes is run. The file comes from the pinned
clang's syntax tree of the module's sources (`mutate_tool constants`), compiled with the module's own command: it depends on the code
alone, so a grade is the same for the same tree. No product code runs to make it.
"""

load("@prelude//cxx:comp_db.bzl", "CxxCompilationDbInfo")

def constants_file(actions, tool, sources: list, cell: str, root, command, out) -> None:
    """The one action both users share: SOURCES compiled with COMMAND (everything but the source and the output)."""
    actions.run(
        cmd_args(tool, "constants", [cmd_args("--src", s) for s in sources], "--out", out.as_output(), "--product-cell", cell, "--product-root", root, "--", command),
        category = "module_constants",
    )

def _compiled(module: Dependency) -> list:
    db = module.get(CxxCompilationDbInfo)
    return [src for src in db.info.values() if not src.is_header] if db != None else []

def _constants_impl(ctx: AnalysisContext) -> list[Provider]:
    units = _compiled(ctx.attrs.module)
    out = ctx.actions.declare_output("constants.txt")
    label = ctx.attrs.module.label
    command = cmd_args(units[0].cxx_compile_cmd.base_compile_cmd, units[0].cxx_compile_cmd.argsfile.cmd_form)
    constants_file(ctx.actions, ctx.attrs.tool[RunInfo], [u.src for u in units], label.cell, label.cell_root, command, out)
    return [DefaultInfo(default_output = out)]

# Anonymous, so the tests that link one module share one action.
_module_constants = anon_rule(
    impl = _constants_impl,
    attrs = {"module": attrs.dep(), "tool": attrs.exec_dep(providers = [RunInfo])},
    artifact_promise_mappings = {"constants": lambda providers: providers[DefaultInfo].default_outputs[0]},
)

CONSTANTS_ATTRS = {"_constants_tool": attrs.exec_dep(default = "gate//native:mutate_tool", providers = [RunInfo])}

def _is_the_gates(module: Label, gate: Label) -> bool:
    """Where the gate is the root cell (its own selftests) no cell name tells its libraries apart: their packages do."""
    return module.cell == gate.cell and module.package.split("/")[0] in ["ctest", "rt", "third_party"]

def _is_test_code(module: Dependency) -> bool:
    """Every source is under a `tests/` directory: a kit for tests, as `magic-literal` tells it apart (docs/structure.md)."""
    places = ["{}/{}".format(module.label.package, unit.src.short_path).split("/")[:-1] for unit in _compiled(module)]
    return len([place for place in places if "tests" not in place]) == 0

def linked_constants(ctx: AnalysisContext) -> list[Artifact]:
    """One file for each product module that a test names in its `deps`; none for a module without sources or a kit for tests."""
    modules = [
        d
        for d in ctx.attrs.linked
        if d.label.cell == ctx.label.cell and not _is_the_gates(d.label, ctx.attrs._constants_tool.label) and not _is_test_code(d)
    ]
    return [
        ctx.actions.anon_target(_module_constants, {"module": d, "tool": ctx.attrs._constants_tool}).artifact("constants")
        for d in modules
    ]
