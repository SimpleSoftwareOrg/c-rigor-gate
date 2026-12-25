"""`toolchains//:cxx`: the C/C++ toolchain of the target platform (wasm32, Android NDK or Linux)."""

load("@prelude//cxx:cxx_toolchain_types.bzl", "CxxToolchainInfo")
load(":undeclared.bzl", "undeclared_header")

def _with_error_handler(info: CxxToolchainInfo) -> CxxToolchainInfo:
    fields = {name: getattr(info, name) for name in dir(info) if name != "to_json"}
    fields["cxx_error_handler"] = undeclared_header
    return CxxToolchainInfo(**fields)

def _cxx_select_impl(ctx: AnalysisContext) -> list[Provider]:
    chosen = ctx.attrs.wasm if ctx.attrs.use_wasm else ctx.attrs.android if ctx.attrs.use_android else ctx.attrs.host
    return [_with_error_handler(p) if isinstance(p, CxxToolchainInfo) else p for p in chosen.providers]

cxx_select = rule(
    impl = _cxx_select_impl,
    attrs = {
        "android": attrs.toolchain_dep(),
        "host": attrs.toolchain_dep(),
        "use_android": attrs.bool(),
        "use_wasm": attrs.bool(),
        "wasm": attrs.toolchain_dep(),
    },
    is_toolchain_rule = True,
)
