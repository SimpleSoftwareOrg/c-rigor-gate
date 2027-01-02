"""What leaves a product: the names that its targets hand to code outside. The check of callers does not see a call from there, so each of these
names is a use that nobody checked (docs/promise.md, "Functions that leave the product").

Every kind of rule in rules/ stands in one of the three tables, and `selftest/files.sh` compares them with the rules: a new kind has to be put
into one of them. A kind that stands in none of them ends the grade of a product with a proved promise."""

load("@gate//rules:grade_product.bzl", "attribute", "labels_of", "linked_labels", "module_label", "module_links", "owned_modules", "reached_modules")

# The linker keeps every name inside that this attribute does not have. An APK holds a checked `android_so`, and that is where its names are.
EXPORTS_BY_LIST = {"android_so": "exports", "shared_object": "symbol", "wasm_module": "exports"}

# An archive hides nothing. A library that the product links is called by modules that the check reads, or it leaves with one of the targets above.
# One that no module of the product links is there for somebody else. Only the targets of `c_library` and its relatives count: the macros make other
# `cxx_library` targets too, for an Android object and for the facts of a test.
EXPORTS_ALL = ["cxx_library"]

# A program, which hands out no name, a test or a run of one, or a target that holds no code of a product for anybody to call.
EXPORTS_NONE = [
    "_c_catalog_unit",
    "android_version_script",
    "apk",
    "apk_check",
    "apk_lab",
    "c_android_facts",
    "c_android_structure_rule",
    "c_catalog_gen",
    "c_embed_gen",
    "c_enum_gen",
    "c_facts",
    "c_fuzz_facts",
    "c_msan_facts",
    "c_mutants_rule",
    "c_san_facts",
    "c_structure_rule",
    "c_tsan_facts",
    "cov_report",
    "csrc",
    "ctest_results",
    "cxx_binary",
    "cxx_test",
    "event_glue_gen",
    "fuzz_run",
    "model_check",
    "model_results",
    "mutsrc",
    "needed_product",
    "objection_run",
    "perf_results",
    "promise_details",
    "promise_proof",
    "promise_proved",
    "runtime_names",
    "sim_merge",
    "sim_run",
    "sim_soak",
    "third_party_symbols",
    "third_party_tree",
]

def _check_kinds(product):
    known = {kind: True for kind in list(EXPORTS_BY_LIST.keys()) + EXPORTS_ALL + EXPORTS_NONE}
    for kind in sorted(product.kinds.keys()):
        if kind not in known:
            fail("{}: rules/grade_exports.bzl does not say what a target of the kind {} hands to code outside of the product".format(
                labels_of(product, kind)[0], kind))

def _names(label, node, kind):
    value = attribute(node, EXPORTS_BY_LIST[kind])
    names = [value] if type(value) == "string" else value
    if type(names) != "list" or not names:
        fail("{}: its attribute {} does not name what it hands to code outside".format(label, EXPORTS_BY_LIST[kind]))
    return sorted(names)

def _all_links(product, owned):
    """The links of every library, also of those that are no modules of their own and stand between two modules."""
    found = {module_label(product, label): linked_labels(product, node) for label, node in product.kinds.get("cxx_library", {}).items()}
    found.update(module_links(product, owned))
    return found

def caller_exports(product, promised):
    """[target, names, promises] for each target that can hand a promised function to code outside, sorted by target. `promised` is the module of
    each proved promise, and `promises` are the positions there that the target links. `names` is None where the target hides nothing."""
    _check_kinds(product)
    owned = owned_modules(product)
    links = _all_links(product, owned)
    targets = {}
    for kind in EXPORTS_BY_LIST:
        for label, node in product.kinds.get(kind, {}).items():
            target = module_label(product, label)
            targets[target] = _names(target, node, kind)
            links[target] = links.get(target, []) + linked_labels(product, node)
    links[""] = [link for module in list(owned.keys()) + list(targets.keys()) for link in links[module]]
    linked = reached_modules(links, "")
    for label, (node, _) in owned.items():
        if attribute(node, "kind") == "c_library" and label not in linked:
            targets[label] = None
    found = []
    for target in sorted(targets.keys()):
        reached = reached_modules(links, target)
        promises = [number for number, module in enumerate(promised) if module in reached]
        if promises:
            found.append(struct(target = target, names = targets[target], promises = promises))
    return found
