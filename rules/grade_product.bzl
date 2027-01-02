"""What the product's packages hold: the targets of every gate rule, and the layout `mutants` and the witness gates read."""

LIBRARY_KINDS = ["cxx_library", "prebuilt_cxx_library"]
MODULE_KINDS = ["cxx_library", "cxx_binary", "cxx_test", "mutsrc"]
LINKS = ["deps", "exported_deps"]
OWN_FACTS = {"c_facts": ["c_library", "c_binary"], "c_android_facts": ["c_android_so"]}   # the kinds of modules that are no test
READ_KINDS = MODULE_KINDS + ["c_android_facts", "c_facts", "ctest_results", "fuzz_run", "promise_details", "sim_run"]
READ = LINKS + ["binary", "facts_deps", "facts_name", "srcs", "real_stack", "system_libs", "test", "threads",
                "proved", "sources", "unwind", "generated", "paths", "kind", "module"]

def attribute(node, name, default = None):
    value = node.get_attr(name) if node.has_attr(name) else None
    return default if value == None else value

def _kind(node):
    return str(node.rule_type).rpartition(":")[2]

def _by_kind(nodes):
    kinds = {}
    for node in nodes:
        kinds.setdefault(_kind(node), {})[str(node.label)] = node
    return kinds

def _selects(nodes):
    """{target: why} where this script would read a `select`. The gate's macros write plain values, and `buckfiles` refuses a `select`
    in a product, so for the other judges such a product does not load."""
    found = {}
    for node in nodes:
        names = [name for name in READ if type(attribute(node, name)).startswith("bxl.Select")] if _kind(node) in READ_KINDS else []
        if names:
            found[str(node.label)] = "a select in " + ", ".join(names)
    return found

def load_product(ctx, cell, packages):
    """`kinds`: {rule: {label: node}}; `broken`: {package or target: why it does not load}; `generated`: the packages the driver wrote."""
    loaded, failed = ctx.lazy.unconfigured_target_nodes_keep_going(cell + "//...").resolve()
    selects = _selects(loaded)
    generated = {package: _by_kind(ctx.unconfigured_targets("project//grade/{}/{}:".format(cell, package))) for package in packages}
    return struct(
        cell = cell,
        kinds = _by_kind([node for node in loaded if str(node.label) not in selects]),
        broken = {str(package): error.message for package, error in failed.items()} | selects,
        generated = generated,
    )

def no_product(cell):
    """Where the driver wants no build: the tree is not whole, or the toolchain is not the pinned one."""
    return struct(cell = cell, kinds = {}, broken = {}, generated = {})

def labels_of(product, kind):
    return sorted(product.kinds.get(kind, {}).keys())

def shown_label(product, label):
    """A label as every result writes it: `root//pkg:name` for the product's, `root//gate-perf:name` for the gate's of this grade."""
    for prefix in [product.cell + "//", "project//grade/{}/".format(product.cell)]:
        if label.startswith(prefix):
            return "root//" + label[len(prefix):]
    return label

def module_label(product, label):
    """As the facts and the policy write it: `//pkg:name`; a label of another cell keeps its cell."""
    return shown_label(product, label).removeprefix("root")

def linked_labels(product, node):
    return [module_label(product, str(dep)) for name in LINKS for dep in attribute(node, name, [])]

def _external(ctx, links):
    """{label: its links} of every library of another cell that the product reaches."""
    found, asked = {}, {}
    pending = [dep for deps in links.values() for dep in deps if not dep.startswith("//")]
    for _ in range(1000):
        pending = [dep for dep in {dep: True for dep in pending}.keys() if dep not in asked]
        if not pending:
            return found
        asked.update({dep: True for dep in pending})
        nodes = ctx.lazy.join_all([ctx.lazy.unconfigured_target_node(dep).catch() for dep in pending]).resolve()
        libraries = {dep: node.unwrap() for dep, node in zip(pending, nodes) if node.is_ok() and _kind(node.unwrap()) in LIBRARY_KINDS}
        found.update({dep: [str(link) for name in LINKS for link in attribute(node, name, [])] for dep, node in libraries.items()})
        pending = [link for dep in libraries for link in found[dep]]
    fail("the links of the product's libraries do not end")

def _load_nodes(ctx, labels):
    if not labels:
        return {}
    results = ctx.lazy.join_all([ctx.lazy.unconfigured_target_node(label).catch() for label in labels]).resolve()
    return {label: result.unwrap() for label, result in zip(labels, results) if result.is_ok()}

def _promise_nodes(product):
    mutsrcs = {module_label(product, label): node for label, node in product.kinds.get("mutsrc", {}).items()}
    libraries = {}
    for kind in LIBRARY_KINDS:
        for label, node in product.kinds.get(kind, {}).items():
            libraries[module_label(product, label)] = node
    return mutsrcs, libraries

def _node_links(product, node, product_next, external):
    for name in LINKS:
        for dep in attribute(node, name, []):
            label = module_label(product, str(dep))
            if label.startswith("//"):
                product_next.append(label)
            else:
                external[label] = True

def _check_external(ctx, product, target, external):
    seen = {}
    pending = sorted(external.keys())
    for _ in range(1000):
        todo = [label for label in pending if label not in seen]
        if not todo:
            return
        for label in todo:
            seen[label] = True
        loaded = _load_nodes(ctx, todo)
        pending = []
        for label in todo:
            node = loaded.get(label)
            if node == None:
                fail("promise target {}: library {} cannot be read".format(target, label))
            if attribute(node, "srcs", []):
                fail("promise target {}: source of another cell in {} cannot be proved".format(target, label))
            for name in LINKS:
                for dep in attribute(node, name, []):
                    link = module_label(product, str(dep))
                    if not link.startswith("//") and link not in seen:
                        pending.append(link)
    fail("promise target {}: the libraries of another cell do not end".format(target))

def _promise_sources(product, ctx, mutsrcs, libraries, target, module):
    sources = {}
    seen = {}
    external = {}
    pending = [module]
    for _ in range(1000):
        if not pending:
            break
        next_pending = []
        for label in pending:
            if label in seen:
                continue
            seen[label] = True
            node = mutsrcs.get(label + "_mutsrc")
            if node != None:
                if attribute(node, "generated", []):
                    fail("promise target {}: generated source in {} cannot be proved".format(target, label))
                for path in attribute(node, "paths", []):
                    sources[str(path)] = True
                for dep in attribute(node, "deps", []):
                    link = module_label(product, str(dep))
                    if link.startswith("//"):
                        next_pending.append(link)
                    else:
                        external[link] = True
                continue
            library = libraries.get(label)
            if library == None:
                fail("promise target {}: library {} cannot be read".format(target, label))
            if attribute(library, "srcs", []):
                fail("promise target {}: source without a mutsrc in {} cannot be proved".format(target, label))
            _node_links(product, library, next_pending, external)
        pending = next_pending
    if pending:
        fail("promise target {}: the module sources do not end".format(target))
    _check_external(ctx, product, target, external)
    return sorted(sources.keys())

def promise_targets(product, ctx):
    """The promise source files of the loaded targets: path, label, prove, bound and module sources, sorted by path."""
    found = {}
    mutsrcs, libraries = _promise_nodes(product)
    for label, node in product.kinds.get("promise_details", {}).items():
        target = module_label(product, label).removesuffix("_promise")
        prove = attribute(node, "proved", False)
        unwind = attribute(node, "unwind", 0) if prove else None
        module = module_label(product, str(attribute(node, "module", "")))
        sources = _promise_sources(product, ctx, mutsrcs, libraries, target, module) if prove else []
        for path in attribute(node, "sources", []):
            found[path] = {"path": path, "target": target, "prove": prove, "unwind": unwind, "sources": sources}
    return [found[key] for key in sorted(found.keys())]

def _in_package(label, path):
    package = label.removeprefix("//").rpartition(":")[0]
    return (package + "/" if package else "") + path

def _module_sources(label, node):
    """The sources of a module: its own, and those that a build rule makes for it."""
    names = attribute(node, "srcs", []) + attribute(node, "generated", [])
    return sorted([_in_package(label, path) for path in names])

def owned_modules(product):
    """{module: (its facts, whether it is a shared object of another platform)} of every library, binary and shared object of the product."""
    found = {}
    for kind, owners in OWN_FACTS.items():
        for label, node in product.kinds.get(kind, {}).items():
            if attribute(node, "kind") in owners:
                name = module_label(product, label).rpartition(":")[0] + ":" + attribute(node, "facts_name")
                found[name] = (node, kind == "c_android_facts")
    return found

def module_links(product, owned):
    """{module: the modules that it links itself} of what `owned_modules` gives."""
    return {label: [module_label(product, str(dep)) for dep in attribute(node, "facts_deps", [])] for label, (node, _) in owned.items()}

def reached_modules(links, start):
    seen = {start: True}
    pending = [start]
    for _ in range(len(links) + 2):
        pending = {link: True for label in pending for link in links.get(label, []) if link not in seen}.keys()
        if not pending:
            return seen
        seen.update({link: True for link in pending})
    fail("the links of {} do not end".format(start))

def caller_modules(product, promised):
    """The modules that can call a promised function, sorted by label. `promised` is the module of each proved promise; `promises` of a module are the
    positions there that it is or links to, also through other libraries. `platform` is why nothing of the module can be read, or None; `directory`
    is its name as a path."""
    owned = owned_modules(product)
    links = module_links(product, owned)
    for module in promised:
        if module not in owned or not _module_sources(module, owned[module][0]):
            fail("{}: it has a proved promise and no source of its own, so the callers of the promised function are not known".format(module))
    found = []
    for label in sorted(owned.keys()):
        node, other_platform = owned[label]
        reached = reached_modules(links, label)
        promises = [number for number, module in enumerate(promised) if module in reached]
        sources = _module_sources(label, node)
        if promises and sources:
            found.append(struct(label = label, promises = promises, sources = sources, platform = "other-platform" if other_platform else None,
                                directory = label.removeprefix("//").replace(":", "/+")))
    return found

def read_layout(ctx, product, apart, with_perf):
    """The layout of the mutants plan: `apart` are the integration and simulation tests, `with_perf` adds the binaries of `gate-perf`.
    None, which no judge takes, when it would not be whole: a package does not load, or a raw rule gives results of what is no test."""
    nodes = {}
    for kinds in [product.kinds] + ([product.generated["gate-perf"]] if with_perf and "gate-perf" in product.generated else []):
        for kind in MODULE_KINDS:
            nodes.update({module_label(product, label): (kind, node) for label, node in kinds.get(kind, {}).items()})
    behind = {module_label(product, str(node.get_attr("binary"))): True for kind in ["fuzz_run", "sim_run"] for node in product.kinds.get(kind, {}).values()}
    tests = {module_label(product, str(node.get_attr("test"))): True for node in product.kinds.get("ctest_results", {}).values()}
    if product.broken or [label for label in tests if label not in nodes]:
        return None
    libraries = [label for label in nodes if label + "_mutsrc" in nodes]
    binaries = [label for label, (kind, _) in nodes.items() if kind == "cxx_binary" and label not in behind]
    ours = {label: linked_labels(product, nodes[label][1]) for label in {label: True for label in libraries + binaries + tests.keys()}}
    external = _external(ctx, {label: linked_labels(product, node) for label, (_, node) in nodes.items()})
    return {
        "apart": sorted([label for label in apart if label in tests]),
        "binaries": sorted(binaries),
        "deps": {label: [dep for dep in links if dep.startswith("//")] for label, links in ours.items()},
        "external": sorted(external.keys()),
        "libs": sorted(libraries),
        "links": ours | external,
        "sourceless": sorted([label for label in libraries if not attribute(nodes[label + "_mutsrc"][1], "srcs", [])]),
        "tests": sorted(tests.keys()),
    }
