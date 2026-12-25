"""What a build says about a header a compile did not find (#841): the source, the header and the argument that declares it."""

_BEFORE = ": fatal error: '"
_AFTER = "' file not found"

def undeclared_header(ctx: ActionErrorCtx) -> list[ActionSubError]:
    found = []
    for line in ctx.stderr.splitlines():
        place, before, rest = line.partition(_BEFORE)
        header, after, _ = rest.partition(_AFTER)
        if not before or not after:
            continue
        source = place.rsplit(":", 2)[0]
        found.append(ctx.new_sub_error(
            category = "undeclared_header",
            message = "{} includes \"{}\", which its target does not declare: add a header of the target's own to `private_headers`, or the library that exports it to `deps`".format(source, header),
            show_in_stderr = True,
        ))
    return found
