"""The two BXL entries of `rigor objection`: compile the two checks in the head tree, and build and run the one input in the witness tree."""

load("@gate//rules:grade_evidence.bzl", "build_evidence", "is_built")
load("@gate//rules:grade_first.bzl", "RELEASE")

def _label(plan, target):
    return "project//grade/{}/objection:{}".format(plan["cell"], target)

def objection_check(ctx, plan):
    found = build_evidence(ctx, [(RELEASE, _label(plan, "empty"), ""), (RELEASE, _label(plan, "real"), "")])
    ctx.output.print_json({
        "empty": is_built(found, RELEASE, _label(plan, "empty")),
        "plan": plan["id"],
        "real": is_built(found, RELEASE, _label(plan, "real")),
    })

def objection_run(ctx, plan):
    key = (RELEASE, _label(plan, "result"), "")
    found = build_evidence(ctx, [key])
    built = is_built(found, RELEASE, key[1])
    token = ctx.output.ensure(found[key]) if built else None
    ctx.output.print_json({"built": built, "plan": plan["id"], "token": token})
