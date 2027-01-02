"""The promise-callers actions: read the modules that can call a proved promise, check each module, lay out the plan and the results.

The texts are the ones that the release build preprocesses: each source of a module, also one that a build rule makes, with the compile command
that its library or binary gives it, and each promise file as the proof of `promise-weaker` reads it."""

load("@prelude//cxx:comp_db.bzl", "CxxCompilationDbInfo")
load("@gate//rules:flavours.bzl", "FLAVOUR_SHELL", "text_words")
load("@gate//rules:grade_exports.bzl", "caller_exports")
load("@gate//rules:grade_product.bzl", "caller_modules", "module_label")
load("@gate//rules:grade_promises.bzl", "JSON_SHELL", "TEXT_SHELL", "built_texts", "gate_tool")

LEAST_UNWIND = 16

# One action for each source: OUT holds the text (`text.i`), its sha256 (`sum`) and the files that its line markers name (`files`). RAW is a text
# that is already there, or - to preprocess in every flavour (rules/flavours.bzl) with the words that follow. Without a text `text.i` is empty:
# the check then says so, where a failed action would end the grade without a result.
_READ = r"""set -u
out=$1 cell=$2 raw=$3
shift 3
refuse() { echo "caller text: $*" >&2; exit 1; }
""" + TEXT_SHELL + FLAVOUR_SHELL + r"""names_from_root() { # names_from_root TEXT: the line markers name what the build made or put into a header tree by its place in its cell, without the
  # hash of that tree, which another header of the library would change; a file of another cell keeps the name of its cell in front
  made='buck-out/v2/art/'
  tree='/\([^"]*/\)\{0,1\}__[^/"]*__/[0-9a-f]*/buck-headers/'
  sed -e 's|^\(# [0-9][0-9]* "\)'"$made$cell$tree"'|\1|' -e 's|^\(# [0-9][0-9]* "\)'"$made"'\([a-z_]*\)'"$tree"'|\1\2/|' \
    -e 's|^\(# [0-9][0-9]* "\)'"$made$cell"'/[0-9a-f]*/\([^"]*/\)\{0,1\}__[^/"]*__/|\1\2|' "$1"
}
scratch=${BUCK_SCRATCH_PATH:?}
mkdir -p "$scratch" "$out" || refuse "cannot make its directories"
if [ "$raw" = - ]; then
  raw=$scratch/made.i flavour_dir=$scratch
  flavoured "$raw" "$@" || : > "$raw"
fi
built_text "$raw" "$scratch/text.i"
[ -e "$scratch/text.i" ] || : > "$scratch/text.i" || refuse "cannot write an empty text"
names_from_root "$scratch/text.i" > "$out/text.i" || refuse "cannot name the files of its text"
sum=$(sha256sum < "$out/text.i") && printf '%s\n' "${sum%% *}" > "$out/sum" || refuse "cannot read its text"
sed -n 's/^# [0-9][0-9]* "\([^"\\]*\)"[ 0-9]*$/\1/p' "$out/text.i" > "$scratch/files" && LC_ALL=C sort -u "$scratch/files" > "$out/files" ||
  refuse "cannot list the files of its text"
exit 0
"""

# OUT holds `result.json`, or `why` when the runner gave no answer (exit 2) or a text is missing. Any other end of the runner fails the action.
_CHECK = r"""set -u
out=$1 run=$2 cbmc=$3 llvm=$4 sysroot=$5 unwind=$6 work=$7
refuse() { echo "caller check: $*" >&2; exit 1; }
[ -x "$run" ] || refuse "missing promise runner"
[ -x "$llvm/bin/clang-19" ] || refuse "missing clang-19"
[ -x "$cbmc/usr/bin/cbmc" ] || refuse "missing cbmc"
said=${BUCK_SCRATCH_PATH:?}/said
mkdir -p "$BUCK_SCRATCH_PATH" "$out" || refuse "cannot make its directories"
stop() { printf '%s' "$1" > "$out/why" || refuse "cannot write its answer"; exit 0; }
set --
kind=none
while read -r kind text path; do
  [ "$kind" != end ] || break
  [ -f "$text/text.i" ] || refuse "missing the text of $path"
  [ -s "$text/text.i" ] || stop "the release build gives no text of $path"
  case $kind in
    promise | promise-here) set -- "$@" "--$kind" "$text/text.i" ;;
    source) set -- "$@" --source "$text/text.i" --source-path "/$path" ;;
    *) refuse "unknown work: $kind" ;;
  esac
done < "$work"
[ "$kind" = end ] && [ "$#" -gt 0 ] || refuse "its work is not whole"
code=0
"$run" --callers --every-caller --cbmc "$cbmc/usr/bin/cbmc" --cpp "$llvm/bin/clang-19" --sysroot "$sysroot" --unwind "$unwind" \
  --out "$out/result.json" "$@" > "$said" 2>&1 || code=$?
case $code in
  0 | 1) [ -s "$out/result.json" ] || refuse "the runner ended with $code and wrote no result" ;;
  2)
    [ ! -e "$out/result.json" ] || refuse "the runner gave no answer and wrote a result"
    why=$(sed -n 's/^promise: \(no verdict: \)\{0,1\}//p' "$said" | head -n 1 | LC_ALL=C tr -cd ' -~' | cut -c 1-300)
    stop "${why:-the runner gave no reason}" ;;
  *) refuse "the runner ended with $code: $(grep -a '^promise: ' "$said" | head -n 3 | cut -c 1-300)" ;;
esac
exit 0
"""

# The plan of the judge: the digests are the ones that the reading actions wrote, never the ones of a result. `files` are all names that the line
# markers of the module's texts give, for a call can stand in a header. WORK has a line for each module, then one for each of its promises and
# sources. The targets that hand promised functions to code outside follow: a line with `list` or `all`, then their promises and the names of a list.
_PLAN = r"""set -u
plan=$1 results=$2 work=$3
refuse() { echo "caller plan: $*" >&2; exit 1; }
""" + JSON_SHELL + r"""scratch=${BUCK_SCRATCH_PATH:?}
mkdir -p "$scratch" "$results" || refuse "cannot make its directories"
lines_json() { # lines_json FILE: its lines as a list of texts
  lines_mark=''
  printf '['
  while IFS= read -r line; do
    printf '%s' "$lines_mark"
    jstr "$line"
    lines_mark=','
  done < "$1"
  printf ']'
}
end_module() {
  [ "$number" != 0 ] || return 0
  case $made in
    unread | all) printf ',"promises":%s}' "$(names_json "$scratch/promises")" && return 0 ;;
    list) printf ',"names":%s,"promises":%s}' "$(lines_json "$scratch/files")" "$(names_json "$scratch/promises")" && return 0 ;;
  esac
  LC_ALL=C sort -u "$scratch/files" | grep -v '^$' > "$scratch/names" || refuse "cannot list the files of a module"
  printf ',"files":%s,"promises":%s,"sources":[%s]' "$(lines_json "$scratch/names")" "$(names_json "$scratch/promises")" "$(cat "$scratch/sources")"
  if [ -s "$made/result.json" ]; then
    cp "$made/result.json" "$results/$number.json" || refuse "cannot copy a result"
    printf ',"result":"%s.json"}' "$number"
  elif [ -s "$made/why" ]; then
    printf ',"result":null,"why":%s}' "$(jstr "$(cat "$made/why")")"
  else
    refuse "a check says neither its result nor why there is none"
  fi
}
begin_module() { # begin_module WHY LABEL: WHY nothing of the module can be read, or -
  number=$((number + 1)) made='' mark=''
  : > "$scratch/files" && : > "$scratch/promises" && : > "$scratch/sources" || refuse "cannot begin a module"
  [ "$number" = 1 ] || printf ','
  printf '{"module":%s' "$(jstr "$2")"
  [ "$1" = - ] || { printf ',"unread":%s' "$(jstr "$1")" && made=unread; }
}
begin_export() { # begin_export KIND TARGET: KIND is list, and its names follow, or all
  if [ "$exports" = 0 ]; then printf '],"exports":['; else printf ','; fi
  number=$((number + 1)) exports=1 made=$1
  : > "$scratch/files" && : > "$scratch/promises" || refuse "cannot begin a target"
  printf '{"target":%s' "$(jstr "$2")"
}
add_source() { # add_source TEXT PATH
  { cat "$1/files" && printf '/%s\n' "$2"; } >> "$scratch/files" && read -r sum < "$1/sum" || refuse "missing the text of $2"
  printf '%s{"path":%s,"preprocessed_sha256":%s}' "$mark" "$(jstr "/$2")" "$(jstr "$sum")" >> "$scratch/sources"
  mark=','
}
{
  number=0 exports=0 made='' kind=none
  printf '{"schema":3,"modules":['
  while read -r kind first second; do
    [ "$kind" != end ] || break
    case $kind in
      module) end_module && begin_module "$first" "$second" ;;
      list | all) end_module && begin_export "$kind" "$first" ;;
      name) printf '%s\n' "$first" >> "$scratch/files" ;;
      checked) made=$first ;;
      promise) cat "$first/text.i" >> "$scratch/promises" ;;
      source) add_source "$first" "$second" ;;
      *) refuse "unknown work: $kind" ;;
    esac || refuse "cannot do its work"
  done < "$work"
  [ "$kind" = end ] || refuse "its work is not whole"
  end_module
  [ "$exports" = 1 ] || printf '],"exports":['
  printf ']}\n'
} > "$plan" || refuse "cannot write the plan"
exit 0
"""

def _promised(grade):
    """The proved promises of the head: [(the module that is promised, the source of the promise, its bound, its target)]."""
    modules = {}
    for label, node in grade.product.kinds.get("promise_details", {}).items():
        modules[module_label(grade.product, label).removesuffix("_promise")] = module_label(grade.product, str(node.get_attr("module")))
    return [(modules[entry["target"]], entry["new_source"], entry["new_unwind"], entry["target"])
            for entry in grade.plan.get("promises", []) if entry.get("new_prove")]

def _read(grade, name, raw, command):
    out = grade.actions.declare_output("callers/text/" + name, dir = True)
    grade.actions.run(cmd_args("/bin/sh", "-c", _READ, "read.sh", out.as_output(), grade.product.cell, raw, command), category = "caller_text", identifier = name)
    return out

def _module_texts(grade, module, database):
    """{source: its text} of a module. The build and the facts must name the same sources: one that is left out would never be checked."""
    package = module.label.removeprefix("//").rpartition(":")[0]
    commands = {(package + "/" if package else "") + source.src.short_path: text_words(database, source) for source in database.info.values() if not source.is_header}
    if sorted(commands.keys()) != module.sources:
        fail("{}: the build compiles {}, the facts name {}".format(module.label, sorted(commands.keys()), module.sources))
    return {path: _read(grade, "{}/{}".format(module.directory, path.removeprefix(package + "/")), "-", commands[path]) for path in module.sources}

def _databases(grade, modules):
    """{label: the compilation database} of each module, as the release build compiles it."""
    lazy = grade.ctx.lazy
    nodes = lazy.join_all([lazy.configured_target_node(grade.product.cell + module.label, target_platform = "toolchains//:linux_release") for module in modules]).resolve()
    results = lazy.join_all([lazy.analysis(node) for node in nodes]).resolve()
    return {module.label: result.providers()[CxxCompilationDbInfo] for module, result in zip(modules, results)}

def _work(grade, name, lines):
    return grade.actions.write("callers/" + name, lines + ["end", ""])

def _check(grade, module, promises, texts):
    """One action for each module. The runner asks that the module defines the functions of its own promises (`promise-here`). The inputs are the texts of the module and of the promises that it can reach, so an unchanged module is not checked
    again, also when the product gets another module or promise: the names of the texts say what they are, not their number."""
    out = grade.actions.declare_output("callers/checked/" + module.directory, dir = True)
    lines = [cmd_args("promise-here" if promise.module == module.label else "promise", promise.text, promise.source, delimiter = " ")
             for promise in promises]
    lines += [cmd_args("source", texts[path], path, delimiter = " ") for path in module.sources]
    work = _work(grade, "work/" + module.directory, lines)
    args = cmd_args("/bin/sh", "-c", _CHECK, "check.sh", out.as_output(), gate_tool(grade, "gate//promise:run"), gate_tool(grade, "toolchains//:cbmc_tree"),
                    gate_tool(grade, "toolchains//:llvm"), gate_tool(grade, "toolchains//:sysroot"),
                    str(max([LEAST_UNWIND] + [promise.unwind for promise in promises])), work,
                    hidden = [promise.text for promise in promises] + texts.values())
    grade.actions.run(args, category = "caller_check", identifier = module.label)
    return out

def grade_callers(grade):
    promised = _promised(grade)
    modules = caller_modules(grade.product, [module for module, _, _, _ in promised])
    if not modules:
        plan = grade.actions.write_json("callers/plan.json", {"exports": [], "modules": [], "schema": 3})
        grade.judge(grade, "promise-callers", {"plan": plan, "results": grade.actions.copied_dir("callers/results", {})})
        return
    promises = [struct(module = module, source = source, unwind = unwind, text = _read(grade, "promise/" + source, built_texts(grade, target + "_promise")["prove/{}.i".format(source)], []))
                for module, source, unwind, target in promised]
    databases = _databases(grade, [module for module in modules if module.platform == None])
    lines, inputs = [], [promise.text for promise in promises]
    for module in modules:
        lines.append(cmd_args("module", module.platform or "-", module.label, delimiter = " "))
        reached = [promises[number] for number in module.promises]
        named = [cmd_args("promise", promise.text, delimiter = " ") for promise in reached]
        if module.platform != None:
            lines += named
            continue
        texts = _module_texts(grade, module, databases[module.label])
        checked = _check(grade, module, reached, texts)
        lines.append(cmd_args("checked", checked, delimiter = " "))
        lines += named
        lines += [cmd_args("source", texts[path], path, delimiter = " ") for path in module.sources]
        inputs += [checked] + [text.project(name) for text in texts.values() for name in ["sum", "files"]]
    for export in caller_exports(grade.product, [module for module, _, _, _ in promised]):
        lines.append(cmd_args("all" if export.names == None else "list", export.target, delimiter = " "))
        lines += [cmd_args("promise", promises[number].text, delimiter = " ") for number in export.promises]
        lines += [cmd_args("name", name, delimiter = " ") for name in export.names or []]
    plan = grade.actions.declare_output("callers/plan.json")
    results = grade.actions.declare_output("callers/results", dir = True)
    args = cmd_args("/bin/sh", "-c", _PLAN, "plan.sh", plan.as_output(), results.as_output(), _work(grade, "work.plan", lines), hidden = inputs)
    grade.actions.run(args, category = "caller_plan", identifier = "caller-plan")
    grade.judge(grade, "promise-callers", {"plan": plan, "results": results})
