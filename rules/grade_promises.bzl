"""The promise-weaker actions: preprocess old and new, prove the head, compare pairs, build the manifest.

The proof of the head reads the promise and the sources of its module as the release build preprocesses them: the texts come from the
targets of the product (`[texts]` of rules/promise.bzl), with the library's own compile command and header maps. The base has no targets
here, so the comparison of two revisions preprocesses both in one way of its own. Where that way gives the head another text than the
release build does, the comparison takes the text of the release build."""

load("@prelude//cxx:cxx_toolchain_types.bzl", "CxxToolchainInfo")
load("@gate//rules:c.bzl", "RELEASE_SOURCE_FLAGS")
load("@gate//rules:flavours.bzl", "FLAVOUR_SHELL", "flavours")
load("@gate//rules:grade_open.bzl", "required")

# The words that the scripts of this file and of grade_callers.bzl share. Each script defines `refuse` before them.
ARCHIVE_SHELL = r"""abs() { case $1 in /*) printf '%s' "$1" ;; *) printf '%s/%s' "$PWD" "$1" ;; esac; }
check_archive() {
  sum=$(sha256sum < "$1") || refuse "cannot read $1"
  [ "$sum" = "$2  -" ] || refuse "$1 is not the archive the driver wrote"
  [ "$(wc -c < "$1")" = "$3" ] || refuse "$1 is not the size the driver wrote"
  zeros=$(printf '%02048d' 0)
  [ "$(tail -c 1024 "$1" | od -An -v -tx1 | tr -d ' \n')" = "$zeros" ] || refuse "$1 has no tar end"
}
"""

JSON_SHELL = r"""esc() {
  if printf '%s' "$1" | LC_ALL=C tr -d '\n\t\r' | LC_ALL=C grep -qa '[[:cntrl:]]'; then
    refuse "a promise text has a control character"
  fi
  tab=$(printf '\011')
  printf '%s' "$1" | sed -e ':a' -e '$!{' -e 'N' -e 'ba' -e '}' -e 's/\\/\\\\/g' -e 's/"/\\"/g' \
    -e "s/$tab/\\\\t/g" -e 's/\r/\\r/g' -e 's/\n/\\n/g'
}
jstr() {
  printf '"'
  esc "$1"
  printf '"'
}
names_json() {
  printf '['
  if [ -f "$1" ]; then
    names=$(grep -oE 'ctest_promise_marker_[A-Za-z_][A-Za-z0-9_]*' "$1" 2>/dev/null | sed 's/^ctest_promise_marker_//' | LC_ALL=C sort -u)
    sep=''
    for name in $names; do
      printf '%s' "$sep"
      jstr "$name"
      sep=','
    done
  fi
  printf ']'
}
"""

# `built_text` reads $cell, the name of the product's cell in the build.
TEXT_SHELL = r"""tool_paths() { # tool_paths TEXT: the line markers name the headers of the pinned tools in one way, wherever a build keeps them, without the
  # flag 4, which only C++ has a use for
  sed -e 's|^\(# [0-9][0-9]* "\)[^"]*/__sysroot__/tree/|\1/sysroot/|' -e 's|^\(# [0-9][0-9]* "\)[^"]*/__llvm__/tree/|\1/llvm/|' \
    -e 's|^\(# [0-9][0-9]* "[^"]*".* 3\) 4$|\1|' "$1"
}
built_text() { # built_text TEXT TARGET: the text of the release build, its line markers with paths from the root of the product
  [ -s "$1" ] || return 0
  tool_paths "$1" > "$2.tmp" && sed 's|^\(# [0-9][0-9]* "\)'"$cell"'/|\1|' "$2.tmp" > "$2" || refuse "cannot write the text of the release build"
  rm -f "$2.tmp"
}
"""

_PREPROCESS = r"""set -u
out=$1 plan=$2 plan_sha=$3 product=$4 product_sha=$5 product_size=$6 base=$7 base_sha=$8 base_size=$9
llvm=${10} sysroot=${11} headers=${12} run=${13} cbmc=${14} flags=${15} cell=${16} flavours=${17} count=${18}
shift 18
refuse() { echo "promise preprocess: $*" >&2; exit 1; }
""" + ARCHIVE_SHELL + TEXT_SHELL + FLAVOUR_SHELL + r"""clang="$(abs "$llvm")/bin/clang-19"
sysroot=$(abs "$sysroot")
headers=$(abs "$headers")
run=$(abs "$run")
cbmc="$(abs "$cbmc")/usr/bin/cbmc"
flags=$(abs "$flags")
plan=$(abs "$plan")
product=$(abs "$product")
base=$(abs "$base")
out=$(abs "$out")
[ -x "$clang" ] || refuse "missing clang-19"
[ -d "$sysroot/usr/include" ] || refuse "missing sysroot"
[ -d "$headers/ctest" ] || refuse "missing gate promise headers"
[ -x "$run" ] || refuse "missing promise runner"
[ -x "$cbmc" ] || refuse "missing cbmc"
[ -s "$flags" ] || refuse "missing compiler flags"
sum=$(sha256sum < "$plan") || refuse "cannot read the promise plan"
[ "$sum" = "$plan_sha  -" ] || refuse "the promise plan is stale"
check_archive "$product" "$product_sha" "$product_size"
check_archive "$base" "$base_sha" "$base_size"
scratch=${BUCK_SCRATCH_PATH:?}/promises-pre
mkdir -p "$scratch/old" "$scratch/new" "$out/old" "$out/new" "$out/head" || refuse "cannot make its directories"
flavour_dir=$(abs "$scratch")
tar -xf "$base" -C "$scratch/old" || refuse "cannot unpack base.tar"
tar -xf "$product" -C "$scratch/new" || refuse "cannot unpack product.tar"
# The base has no objects, so the flavours of the toolchain stand for those of the release build.
preprocess_side() {
  root=$1 source=$2 target=$3 shaout=$4 mode=$5
  [ "$source" != "-" ] || return 0
  [ -f "$root/$source" ] || return 0
  hash=$(sha256sum < "$root/$source") || return 0
  printf '%s' "${hash%% *}" > "$shaout" || return 0
  if [ "$mode" = prove ]; then
    (cd "$root" && flavoured "$target.tmp" "$flavours" "$clang" --sysroot="$sysroot" "@$flags" @flavour@ -I. -I"$headers" -DCTEST_PROMISE_PROVE "$source") 2>/dev/null || { rm -f "$target.tmp"; return 0; }
  else
    (cd "$root" && flavoured "$target.tmp" "$flavours" "$clang" --sysroot="$sysroot" "@$flags" @flavour@ -I. -I"$headers" "$source") 2>/dev/null || { rm -f "$target.tmp"; return 0; }
  fi
  [ ! -s "$target.tmp" ] || tool_paths "$target.tmp" > "$target" || refuse "cannot write the text of $source"
  rm -f "$target.tmp"
  return 0
}
plain_text() { # plain_text TEXT PATH: without line markers and empty lines; the name of the file itself from the root of the product
  sed -e '/^# [0-9]/d' -e '/^[[:space:]]*$/d' -e 's|"'"$cell/$2"'"|"'"$2"'"|g' "$1"
}
same_text() {
  [ -s "$1" ] && [ -s "$2" ] || return 1
  plain_text "$1" "$3" > "$scratch/one.txt" && plain_text "$2" "$3" > "$scratch/two.txt" || refuse "cannot compare the texts of $3"
  cmp -s "$scratch/one.txt" "$scratch/two.txt"
}
# The head's promise for the comparison: the text of the comparison's own way, or both texts of the release build where one of them differs.
settle_promise() {
  same_text "$1.prove.i" "$2.prove.i" "$3" && same_text "$1.test.i" "$2.test.i" "$3" && return 0
  rm -f "$1.prove.i" "$1.test.i"
  [ ! -s "$2.prove.i" ] || cp "$2.prove.i" "$1.prove.i" || refuse "cannot take the text of the release build"
  [ ! -s "$2.test.i" ] || cp "$2.test.i" "$1.test.i" || refuse "cannot take the text of the release build"
}
preprocess_source() {
  root=$1 src=$2 built=$3 target=$4 shaout=$5
  [ -f "$root/$src" ] || refuse "missing source: $src"
  hash=$(sha256sum < "$root/$src") || refuse "cannot read source: $src"
  printf '%s' "${hash%% *}" > "$shaout" || refuse "cannot write source hash: $src"
  built_text "$built" "$target"
  [ -s "$target" ] || refuse "cannot preprocess source: $src"
}
while [ "$count" -gt 0 ]; do
  index=$1 oldsrc=$2 newsrc=$3 built_prove=$4 built_test=$5 nsrc=$6
  shift 6
  preprocess_side "$scratch/old" "$oldsrc" "$out/old/$index.prove.i" "$out/old/$index.src.sha" prove
  preprocess_side "$scratch/new" "$newsrc" "$out/new/$index.prove.i" "$out/new/$index.src.sha" prove
  preprocess_side "$scratch/new" "$newsrc" "$out/new/$index.test.i" "$out/new/$index.src.sha" test
  if [ "$newsrc" != - ]; then
    built_text "$built_prove" "$out/head/$index.prove.i"
    built_text "$built_test" "$out/head/$index.test.i"
    settle_promise "$out/new/$index" "$out/head/$index" "$newsrc"
  fi
  seq=0
  while [ "$nsrc" -gt 0 ]; do
    src=$1 built=$2
    shift 2
    nsrc=$((nsrc - 1))
    preprocess_source "$scratch/new" "$src" "$built" "$out/head/$index.src.$seq.i" "$out/head/$index.src.$seq.sha"
    seq=$((seq + 1))
  done
  count=$((count - 1))
done
exit 0
"""

_PROOF = r"""set -u
out=$1 run=$2 cbmc=$3 llvm=$4 sysroot=$5 pre=$6 index=$7 unwind=$8
shift 8
: > "$out" || exit 1
refuse() { echo "promise proof: $*" >&2; exit 1; }
[ -x "$run" ] || refuse "missing promise runner"
clang="$llvm/bin/clang-19"
[ -x "$clang" ] || refuse "missing clang-19"
cbmc_bin="$cbmc/usr/bin/cbmc"
[ -x "$cbmc_bin" ] || refuse "missing cbmc"
said="${BUCK_SCRATCH_PATH:?}/said"
mkdir -p "${BUCK_SCRATCH_PATH:?}" || refuse "cannot make its directory"
input="$pre/head/$index.prove.i"
test_input="$pre/head/$index.test.i"
[ -s "$input" ] && [ -s "$test_input" ] || exit 0
rc=0
"$run" --cbmc "$cbmc_bin" --cpp "$clang" --sysroot "$sysroot" --input "$input" --test-input "$test_input" --unwind "$unwind" --out "$out" "$@" > "$said" 2>&1 || rc=$?
case $rc in
  0|1) ;;
  *) refuse "runner failed with status $rc: $(grep -a '^promise: ' "$said" | head -n 3 | cut -c 1-300)" ;;
esac
exit 0
"""

_COMPARE = r"""set -u
out=$1 run=$2 cbmc=$3 llvm=$4 sysroot=$5 pre=$6 index=$7 old_unwind=$8 new_unwind=$9
: > "$out" || exit 1
refuse() { echo "promise compare: $*" >&2; exit 1; }
[ -x "$run" ] || refuse "missing promise runner"
clang="$llvm/bin/clang-19"
[ -x "$clang" ] || refuse "missing clang-19"
cbmc_bin="$cbmc/usr/bin/cbmc"
[ -x "$cbmc_bin" ] || refuse "missing cbmc"
said="${BUCK_SCRATCH_PATH:?}/said"
mkdir -p "${BUCK_SCRATCH_PATH:?}" || refuse "cannot make its directory"
old="$pre/old/$index.prove.i"
new="$pre/new/$index.prove.i"
test_input="$pre/new/$index.test.i"
[ "$old_unwind" != - ] || { old=$new old_unwind=$new_unwind; }
[ -s "$old" ] && [ -s "$new" ] || exit 0
[ -s "$test_input" ] || refuse "missing test text for $index"
old_sum=$(sha256sum < "$old") || exit 1
new_sum=$(sha256sum < "$new") || exit 1
if [ "$old_sum" = "$new_sum" ] && [ "$new_unwind" -ge "$old_unwind" ]; then
  rc=0
  "$run" --compare "$old" "$new" --test-input "$test_input" --check-pair --cbmc "$cbmc_bin" --cpp "$clang" --sysroot "$sysroot" \
    --old-unwind "$old_unwind" --new-unwind "$new_unwind" --out /dev/null > "$said" 2>&1 || rc=$?
  case $rc in
    0) exit 0 ;;
    *) refuse "runner failed with status $rc: $(grep -a '^promise: ' "$said" | head -n 3 | cut -c 1-300)" ;;
  esac
fi
rc=0
"$run" --compare "$old" "$new" --test-input "$test_input" --cbmc "$cbmc_bin" --cpp "$clang" --sysroot "$sysroot" \
  --old-unwind "$old_unwind" --new-unwind "$new_unwind" --out "$out" > "$said" 2>&1 || rc=$?
case $rc in
  0|1) ;;
  *) refuse "runner failed with status $rc: $(grep -a '^promise: ' "$said" | head -n 3 | cut -c 1-300)" ;;
esac
exit 0
"""

_MANIFEST = r"""set -u
out=$1 plan=$2 plan_sha=$3 pre=$4 results=$5 files_left=$6
shift 6
refuse() { echo "promise manifest: $*" >&2; exit 1; }
sum=$(sha256sum < "$plan") || refuse "cannot read the promise plan"
[ "$sum" = "$plan_sha  -" ] || refuse "the promise plan is stale"
""" + JSON_SHELL + r"""bytes() {
  if LC_ALL=C tr -d '\n\t\r' < "$1" | LC_ALL=C grep -qa '[[:cntrl:]]'; then
    refuse "a promise text has a control character"
  fi
  data=$(cat "$1") || return 1
  jstr "$data"
}
text_sha() {
  if [ -s "$1" ]; then
    hash=$(sha256sum < "$1") || return 1
    jstr "${hash%% *}"
  else
    printf 'null'
  fi
}
source_sha() {
  if [ -f "$1" ]; then
    data=$(cat "$1") || return 1
    jstr "$data"
  else
    printf 'null'
  fi
}
bound() { if [ "$1" = "-" ]; then printf 'null'; else printf '%s' "$1"; fi; }
sources_json() {
  sj_index=$1 sj_count=$2
  shift 2
  printf '['
  sj_sep=''
  sj_seq=0
  while [ "$sj_count" -gt 0 ]; do
    sj_path=$1
    shift
    printf '%s{"path":%s,"sha256":%s,"preprocessed_sha256":%s}' "$sj_sep" "$(jstr "/$sj_path")" \
      "$(source_sha "$pre/head/$sj_index.src.$sj_seq.sha")" "$(text_sha "$pre/head/$sj_index.src.$sj_seq.i")"
    sj_sep=','
    sj_seq=$((sj_seq + 1))
    sj_count=$((sj_count - 1))
  done
  printf ']'
}
write_proof() {
  path=$1 index=$2 unwind=$3 new_text=$4 new_test=$5 proved=$6
  file="$results/proof-$index.json"
  if [ "$proved" = 1 ] && [ -s "$file" ]; then
    printf '{"path":'; jstr "$path"
    printf ',"prove_sha256":%s,"test_sha256":%s,"unwind":%s,"bytes":' "$new_text" "$new_test" "$unwind"
    bytes "$file"
    printf '}'
  else
    printf 'null'
  fi
}
write_result() {
  path=$1 index=$2 old_path=$3 old_text=$4 new_text=$5
  file="$results/compare-$index.json"
  if [ -s "$file" ]; then
    printf '{"old_path":'; jstr "$old_path"
    printf ',"new_path":'; jstr "$path"
    printf ',"old_sha256":%s,"new_sha256":%s,"bytes":' "$old_text" "$new_text"
    bytes "$file"
    printf '}'
  else
    printf 'null'
  fi
}
{
  printf '{"schema":1,"files":['
  first=1
  while [ "$files_left" -gt 0 ]; do
    index=$1 path=$2 status=$3 target=$4 old_path=$5 old_unwind=$6 new_unwind=$7 old_present=$8 new_present=$9 old_prove=${10} new_prove=${11}
    shift 11
    nsrc=$1
    shift
    files_left=$((files_left - 1))
    old_text=$(text_sha "$pre/old/$index.prove.i")
    new_text=$(text_sha "$pre/new/$index.prove.i")
    old_src=$(source_sha "$pre/old/$index.src.sha")
    new_src=$(source_sha "$pre/new/$index.src.sha")
    new_test=$(text_sha "$pre/head/$index.test.i")
    result_path=$path
    [ "$status" != added ] || result_path=$old_path
    [ "$first" = 1 ] || printf ','
    first=0
    printf '{"path":'; jstr "$path"
    printf ',"status":'; jstr "$status"
    printf ',"target":'; jstr "$target"
    if [ "$status" = added ]; then
      printf ',"old_path":'; if [ "$old_path" = "-" ]; then printf 'null'; else jstr "$old_path"; fi
      printf ',"new_unwind":%s,"new_sha256":%s,"new_text_sha256":%s,"new_test_sha256":%s,"new_promises":%s,"sources":%s,"proof":' "$(bound "$new_unwind")" "$new_src" "$new_text" "$new_test" "$(names_json "$pre/new/$index.prove.i")" "$(sources_json "$index" "$nsrc" "$@")"
      shift "$nsrc"
      write_proof "$path" "$index" "$(bound "$new_unwind")" "$new_text" "$new_test" "$new_prove"
      printf ',"result":'
      if [ "$old_path" = "-" ]; then printf 'null'; else write_result "$path" "$index" "$old_path" "$old_text" "$new_text"; fi
    elif [ "$status" = removed ]; then
      shift "$nsrc"
      printf ',"old_unwind":%s,"old_sha256":%s,"old_text_sha256":%s,"old_promises":%s' "$(bound "$old_unwind")" "$old_src" "$old_text" "$(names_json "$pre/old/$index.prove.i")"
    else
      printf ',"old_unwind":%s,"new_unwind":%s,"old_sha256":%s,"new_sha256":%s,"old_text_sha256":%s,"new_text_sha256":%s,"old_promises":%s,"new_promises":%s,"new_test_sha256":%s,"sources":%s,"proof":' "$(bound "$old_unwind")" "$(bound "$new_unwind")" "$old_src" "$new_src" "$old_text" "$new_text" "$(names_json "$pre/old/$index.prove.i")" "$(names_json "$pre/new/$index.prove.i")" "$new_test" "$(sources_json "$index" "$nsrc" "$@")"
      shift "$nsrc"
      write_proof "$path" "$index" "$(bound "$new_unwind")" "$new_text" "$new_test" "$new_prove"
      printf ',"result":'
      write_result "$path" "$index" "$path" "$old_text" "$new_text"
    fi
    printf '}'
  done
  printf ']}\n'
} > "$out" || refuse "cannot write the manifest"
exit 0
"""

_HEADERS = ["ctest/ctest.h", "ctest/promise.h", "ctest/property.h", "ctest/property_internal.h", "rt/conv.h", "rt/first_page.h", "rt/require.h", "rt/platform.h"]

def gate_tool(grade, label):
    node = grade.ctx.configured_targets(label, target_platform = "toolchains//:linux_release")
    return grade.ctx.analysis(node).providers()[DefaultInfo].default_outputs[0]

def _toolchain(grade):
    node = grade.ctx.configured_targets("toolchains//:cxx", target_platform = "toolchains//:linux_release")
    return grade.ctx.analysis(node).providers()[CxxToolchainInfo]

def promise_headers(grade, name):
    files = {path: grade.ctx.fs.source("gate//" + path) for path in _HEADERS}
    return grade.actions.copied_dir(name, files)

def _option(value):
    return "-" if value == None else str(value)

def _flag(value):
    return "1" if value else "0"

def _archive(grade, name):
    return grade.inputs[name]

def written_archive(grade, name):
    about = grade.plan["archives"][name]
    return [about["sha256"], str(about["size"])]

def _entry_sources(entry):
    return [str(path) for path in entry.get("sources", [])]

def built_texts(grade, label):
    """{its place below `graded`: the text} of a target of the product, as the release build preprocesses it."""
    node = grade.ctx.configured_targets(grade.product.cell + label, target_platform = "toolchains//:linux_release")
    texts = grade.ctx.analysis(node).providers()[DefaultInfo].sub_targets["texts"][DefaultInfo].default_outputs
    return {text.short_path.removeprefix("graded/"): text for text in texts}

def _pre_pairs(grade, plan):
    pairs = []
    for index, entry in enumerate(plan["files"]):
        sources, path = _entry_sources(entry), entry.get("new_source")
        built = built_texts(grade, entry["target"] + "_promise") if path != None else {}
        shipped = built_texts(grade, entry["target"] + "_proof") if sources else {}
        if sorted(shipped.keys()) != sorted(["source/{}.i".format(source) for source in sources]):
            fail("promise target {}: the plan and the build name other sources".format(entry["target"]))
        texts = [built["{}/{}.i".format(kind, path)] for kind in ["prove", "test"]] if path != None else ["-", "-"]
        pairs += [str(index), _option(entry.get("old_source")), _option(path)] + texts + [str(len(sources))]
        for source in sources:
            pairs += [source, shipped["source/{}.i".format(source)]]
    return pairs

def _manifest_args(plan):
    args = []
    for index, entry in enumerate(plan["files"]):
        sources = _entry_sources(entry)
        args += [str(index), entry["path"], entry["status"], entry["target"], _option(entry.get("old_path")),
                 _option(entry.get("old_unwind")), _option(entry.get("new_unwind")),
                 _flag(entry.get("old_present")), _flag(entry.get("new_present")),
                 _flag(entry.get("old_prove")), _flag(entry.get("new_prove")),
                 str(len(sources))] + sources
    return args

def _proof(grade, plan, pre, entry, index):
    out = grade.actions.declare_output("promises/proof-{}.json".format(index))
    unwind = str(entry["new_unwind"])
    args = cmd_args("/bin/sh", "-c", _PROOF, "proof.sh", out.as_output(), gate_tool(grade, "gate//promise:run"),
                    gate_tool(grade, "toolchains//:cbmc_tree"), gate_tool(grade, "toolchains//:llvm"),
                    gate_tool(grade, "toolchains//:sysroot"), pre, str(index), unwind)
    for seq, path in enumerate(_entry_sources(entry)):
        args.add("--source", pre.project("head/{}.src.{}.i".format(index, seq)), "--source-path", "/" + path)
    grade.actions.run(args, category = "promise_proof", identifier = "promise-proof-{}".format(index))
    return out

def _compare(grade, plan, pre, entry, index):
    out = grade.actions.declare_output("promises/compare-{}.json".format(index))
    old_unwind = "-"  # a new promise is held only against itself: its test text says what its proof text says
    if entry.get("old_source") != None:
        old_unwind = str(entry["old_unwind"] if entry.get("old_prove") else 16)
    new_unwind = str(entry["new_unwind"] if entry.get("new_prove") else 16)
    args = cmd_args("/bin/sh", "-c", _COMPARE, "compare.sh", out.as_output(), gate_tool(grade, "gate//promise:run"),
                    gate_tool(grade, "toolchains//:cbmc_tree"), gate_tool(grade, "toolchains//:llvm"),
                    gate_tool(grade, "toolchains//:sysroot"), pre, str(index),
                    old_unwind, new_unwind)
    grade.actions.run(args, category = "promise_compare", identifier = "promise-compare-{}".format(index))
    return out

def grade_promises(grade):
    plan = {"files": grade.plan.get("promises", [])}
    if not plan["files"]:
        manifest = grade.actions.write_json("promises.json", {"schema": 1, "files": []})
        grade.judge(grade, "promise-weaker", {"approvals": required(grade, "approvals.resolved.json"), "promises": manifest})
        return
    pre = grade.actions.declare_output("promises/preprocessed", dir = True)
    product = _archive(grade, "product.tar")
    base = _archive(grade, "base.tar")
    product_sum, product_size = written_archive(grade, "product.tar")
    base_sum, base_size = written_archive(grade, "base.tar")
    plan_file = grade.inputs["promises-plan.json"]
    pre_args = cmd_args("/bin/sh", "-c", _PREPROCESS, "preprocess.sh", pre.as_output(), plan_file,
                        grade.plan["promises_sha256"], product, product_sum, product_size, base, base_sum, base_size,
                        gate_tool(grade, "toolchains//:llvm"), gate_tool(grade, "toolchains//:sysroot"), promise_headers(grade, "promise-headers"),
                        gate_tool(grade, "gate//promise:run"), gate_tool(grade, "toolchains//:cbmc_tree"),
                        grade.actions.write("promises/flags.rsp", RELEASE_SOURCE_FLAGS), grade.product.cell, flavours(_toolchain(grade)),
                        str(len(plan["files"])))
    for item in _pre_pairs(grade, plan):
        pre_args.add(item)
    grade.actions.run(pre_args, category = "promise_preprocess", identifier = "promise-preprocess")
    results = {}
    for index, entry in enumerate(plan["files"]):
        if entry.get("new_prove"):
            results["proof-{}.json".format(index)] = _proof(grade, plan, pre, entry, index)
        if entry.get("new_source") != None:
            results["compare-{}.json".format(index)] = _compare(grade, plan, pre, entry, index)
    result_dir = grade.actions.copied_dir("evidence/promise-results", results)
    manifest = grade.actions.declare_output("promises.json")
    manifest_args = cmd_args("/bin/sh", "-c", _MANIFEST, "manifest.sh", manifest.as_output(), plan_file,
                             grade.plan["promises_sha256"], pre, result_dir, str(len(plan["files"])))
    for item in _manifest_args(plan):
        manifest_args.add(item)
    grade.actions.run(manifest_args, category = "promise_manifest", identifier = "promise-manifest")
    grade.judge(grade, "promise-weaker", {"approvals": required(grade, "approvals.resolved.json"), "promises": manifest})
