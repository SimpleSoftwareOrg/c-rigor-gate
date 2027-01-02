# rigor: the gate decision kernel

`gate/rigor` decides pass/fail. The programs behind it are the C sources of `native/`: `gate/rigor` is a shell script that
builds them with the pinned Buck2 from the commit of its checkout, in a clone of its own, keeps them in `gate/programs`
with their hashes and starts `rigor` (docs/grade.md, "The programs"). Everything fails closed.

## Exit codes and result files
| Exit | Meaning |
|---|---|
| 0 | PASS |
| 1 | FAIL |
| 2 | internal error (unreadable input, unknown field, failure of a tool). Counts as FAIL. |

Each gate subcommand takes `--out FILE` and writes
`{"gate": id, "status": "PASS"|"FAIL", "findings": [...], "metadata": {...}}` as canonical JSON
(sorted keys, compact separators, trailing newline). Findings carry `rule`, `severity`
(`error` or `info`) and rule specific fields; they are sorted and byte-identical on rerun. Anything
volatile (shas of the run, counts, error text) lives only in `metadata`. A result is `FAIL` if
any finding has severity `error`; `info` findings never fail a gate.

On exit 2 with `--out`, the file is replaced by a `FAIL` result with the single finding
`internal-error` (the error text goes in `metadata.error`), so a stale `PASS` can never survive.
`verdict` removes its stale `--out` file instead.

Git is run with no user or system config, `GIT_NO_REPLACE_OBJECTS=1` and `GIT_GRAFT_FILE=/dev/null`
(so `refs/replace/*` and `info/grafts` in the agent's repo cannot rewrite the trees or ancestry
being judged), `-c core.fsmonitor=false -c core.hooksPath=/dev/null`, `--no-ext-diff --no-textconv`, `--ignore-submodules=none`,
`--literal-pathspecs`, and `-z` output, and paths are handled as raw bytes. The graded repository
must be a clone assembled by the gate driver; its own config is not a trusted input.

## Subcommands
### The gate `contract`
It is judged in `rigor grade` and by `rigor judge contract`. Contract keys: `id` (string), `allowed` (globs, required), `protected` (globs, wins over allowed),
`max_files` (non-negative integer), `role` (`implementer`, `test-author`, `audit` or `promise-author`; [witness.md](witness.md), [promise.md](promise.md)). Unknown keys, wrong types and bad globs are exit 2.
Checked: every path in `git diff merge-base(B,H)..H` (renames are two paths: old and new).
Rules: `outside-allowed`, `protected`, `symlink` (any symlink added, changed or removed),
`submodule` (any gitlink), `unsupported-mode`, `bad-path` (`..`, empty or absolute),
`too-many-files`, `approval-in-repo`, `outside-promises`, `promise-outside-role`,
`allowed-not-promises`, `allowed-promises`, `promise-strength-unchecked`, `promise-with-code`,
`promise-removed`.

A file of the product is a promise file when one of the directories in its path inside the product
is named `promises`. A pattern of `allowed` names promises when one of its segments that is not the
last is exactly `promises`; a wildcard never names promises. The role rules do not depend on
`allowed`: a task with role `promise-author` has `outside-promises` for every changed path that is
not a promise path, and every pattern of `allowed` that does not name promises gives
`allowed-not-promises`; every other role has `promise-outside-role` (with `role`) for every changed
promise path, except a promise file removed together with its whole package, and a pattern of
`allowed` that names promises gives `allowed-promises` (with `role`). `patterns` lists the offending
patterns in sorted order, at most 20, with `patterns_total` beside it. A contract with both kinds of
pattern is therefore refused in every role. A contract in the role `promise-author` gets
`promise-strength-unchecked` when the grade does not ask for `mutants-witness`; the judge
`mutants-witness` refuses with the same finding when the role's inputs are missing. The
`promise-weaker` gate compares changed promises across the merge base and head; it does not judge
their strength.

`promise-with-code` fires once per change when it adds, alters or removes at
least one promise file and at least one other `.c`, `.h`, `.inc` or `BUCK` file; it carries sorted
`promises` and `code` lists, each cut at 20 names, with `promises_total` and `code_total` beside
them. `promise-removed` fires once per promise file removed since the merge base unless the whole
package holding its `promises` directory is removed at the head; a rename is a removal and an
addition. The whole package is removed only when the head has no entry of any mode below the
package's directory (`<prefix>/`) and none at its `promises` directory, and never when that
`promises` directory is at the repository root. A module is removed in a change of its own: removing
a promise file whose package is removed at the head gives no `promise-removed`, and no
`promise-with-code` when every code file of the change is a removal, but fires `promise-with-code`
(listing only added and altered code files when no other promise file changed) if the same change
adds or alters a `.c`, `.h`, `.inc` or `BUCK` file outside `promises`. Both rules apply regardless
of `role`, `allowed` or `protected`.

Globs are relative POSIX paths. `*` matches within one segment. `**` must be a whole segment: in
front or in the middle it matches zero or more directories, at the end it matches one or more
path segments. Every other character is literal (no `?`, no `[...]`). Matching is case sensitive.

### `suppressions --repo R --base B --head H [--approvals DIR] [--allowed-signers F] [--human-signers F] [--out F]`
Scans every **added** line (zero-context patch, files forced to text so attributes cannot hide
them) of every non-deleted changed path against the gate's one table of patterns (`native/src/patterns.c`). Rules: `forbidden-pattern` (path, line, pattern id),
`binary-artifact` (added or changed `*.o *.a *.so *.profdata *.profraw`, anywhere in the repo),
plus `approval-in-repo` and `forged-approval`.
An approval of kind `suppression` and scope `<path>:<line>-<pattern id>` covers one violation.

**Secrets (#215, SEC-09).** Four of the patterns find credentials, in any file type, on every added line and on
every line of every graded file (`forbidden-pattern-in-tree` at grade time), like the others:

| Pattern id | What it finds |
|---|---|
| `private-key` | a PEM private-key BEGIN line (`PRIVATE KEY`, with any key type word in front: RSA, EC, DSA, OPENSSH, ENCRYPTED, PGP `... BLOCK`), and a PuTTY key file header |
| `bearer-token` | `Bearer <token>` (any of three spellings of the scheme) whose token looks random: at least 20 characters of the token alphabet, not a placeholder, and a Shannon entropy of at least the floor for its length (below) |
| `cloud-api-key` | provider key formats with a fixed prefix: AWS access key ids, GitHub, GitLab, Slack and npm tokens, Google API keys, Stripe live keys, Anthropic and OpenAI project keys, Azure storage account keys |
| `password-assignment` | a name ending in `password` or `passwd` given a literal: quoted (`password = "<V>"`, `"password": "<V>"`, `:=`, `=>`, `char password[] = "<V>"`), a `#define`, or an unquoted env or shell line (`DB_PASSWORD=<V>`); a value starting with `$ < { % * . (` is a placeholder or an expansion, not a literal, and a value that is a single identifier equal, ignoring case, to the whole name or to its last `_` segment is the name of a field (`#define LN_userPassword "userPassword"`, #318) |

**The entropy floor (#318).** A token of hex digits only is judged as drawn from 16 symbols, any other as drawn from
62 (base62; base64 and the rest of the token alphabet are larger, so their random tokens clear the floor more
easily). A fixed floor misses short random tokens: about 3% of random 20-character hex tokens have less than
3.0 bits per character, and about 0.1% of base62 ones less than 3.5. So the floor depends on the length: it is
3.5 bits (3.0 for hex), lowered to the entropy below which at most one in ten million of
uniformly random tokens of that length falls. That share is computed exactly, from the probability of each
multiset of character counts, and not estimated by sampling or by a normal or
chi-square approximation, which are poor for short tokens. The floor rises from 2.08 bits at 20 hex characters
and 2.97 at 20 others to the fixed floor at 45 hex and 29 other characters; from there on the fixed floor already
misses less than that share. A length-dependent floor was chosen over a character-class test because a random
token can lack any one class (a random 20-character hex token has no letter about once in 12,000 draws), while the
entropy floor keeps every token the #215 floors flagged and only adds the short ones they missed.

A **placeholder** is a token of segments separated by `-` or `_` that are all words of a small fixed list
(lower case, three letters or more), such as `your-access-token-goes-here`. It is
never a `bearer-token` hit, whatever its entropy.

A hit fails unless a signed `suppression` approval names it, or the line itself or the line directly above it holds
the **test-key marker** `THROWAWAY TEST KEY`. That is the comment every key of the
gate's own test PKI already carries (`third_party/tls_peer/pki/*.key.pem`, see `docs/third-party.md`), so a test
fixture is a key with the marker comment on the line above its BEGIN line. The diff scan reads that line from the
file at head when the line itself was not added. The marker accepts only the four secret patterns, never a
suppression pattern. Canaries: `secret-private-key`, `secret-bearer-token`, and the green control
`secret-test-key-green`.

What it still does not show: it is pattern based, so an encoded, split, concatenated or low-entropy secret passes,
as does an unquoted value in an INI or YAML file (`password: <V>`) and a key format not in the list; a password
that equals the name it is assigned to, or a token made only of listed words, passes; a random token from an
alphabet smaller than 62 symbols other than hex (base32, lower-case base36) may fall under the floor more often
than one in ten million; a real key under the marker passes by design (the marker is a declaration, and a reviewer
reads it); secrets in deployed configuration outside the repository are not seen.

### The gates `tests-release`, `tests-san`, `tests-msan`, `tests-tsan` and `witness-tests`
They are judged in `rigor grade` and by `rigor judge`. Test results are a directory of `*.jsonl` files (not recursive):
one `{"id","status","asserts"}` object (plus an optional `reason` string of at most 1024 characters) per test and one
final `{"summary":{"total","passed"}}` per file. The roles `expected` and `previous` are
`{"ids": ["suite/name", ...]}` (gate-owned input; a defect is exit 2). Ids match
`[A-Za-z0-9_.+:-]+/[A-Za-z0-9_.+:-]+`.
Rules: `missing-test`, `duplicate-test`, `test-not-pass`, `no-assertions`,
`unexpected-failing-test`, `malformed-line` (with `reason`), `missing-summary`,
`summary-mismatch`, `no-results`, `expected-empty`, `test-removed` (id in `previous` but not in
`expected`; covered by a `test-removal` approval whose scope is the test id), and the
informational `unexpected-test`.
Every results file must parse completely (#424): each malformed line is one `malformed-line` finding, a file has exactly
one summary and nothing after it (every later line is `line-after-summary`, a second well-formed summary
`second-summary`), and the summary's counts must match the records. `tests-stub` reports the same findings, with the
`mode` of the file. The reasons that `tests-stub` sorts into kinds (`N of M checks failed`, `timeout after N s`,
`no checks executed`) end at `;` or at the very end of the text, not before a final newline. `tests-msan` and `tests-tsan`
read the task contract before the build check, so a bad contract is an internal error even when the build failed.

### `ratchet --old O.toml --new N.toml --spec S.toml [--approvals DIR --repo R --head H] [--allowed-signers F] [--human-signers F] [--out F]`
Old and new are flat TOML: a number or a list of strings per key. The spec has one table per key
with `direction = "down" | "up" | "shrink"`. Rules: `ratchet-regressed`, `missing-key`,
`unspecified-key` (key in new but not in spec), `bad-value`; `new-key` (no baseline yet) is
informational. Two different keys that are written the same (a quoted `"r.a"` beside a nested `r.a`) are refused, exit 2 (#421). An approval of kind `ratchet` and scope `<file name of --new>:<key>` covers a
`ratchet-regressed` finding only. The same kind, with the scope
`<product>:baselines/<check>.toml:sha256:<sha256>`, signs one version of a product's shrink-only baseline in
`rigor grade` ([baselines.md](baselines.md), #35). The kind is shared, so an approval counts for whichever command reads
its exact scope text.

### `promise-weaker --manifest M.json [--approvals DIR --repo R --head H] [--allowed-signers F] [--human-signers F] [--out F]`
Judges the proof and comparison results of every promise file of the merge base and the head (status `changed`, `added`,
`removed` or `unchanged`). Each present file carries the sha256 hashes of its preprocessed prove text
(`old_text_sha256`, `new_text_sha256`, the gate's clang with `-DCTEST_PROMISE_PROVE -E`), the head's preprocessed test text
(`new_test_sha256`, `-E`), its promise lists, and its unwind bounds as non-negative integers, or `null`/absent when that
side has no proof (`prove` is optional in `c_promise`). A proved head file also carries `proof`: the raw `promise-proof/2`
result in `bytes`, bound by `path`, `prove_sha256`, `test_sha256` and `unwind`; its `sources` must match the manifest's
`sources` in path, order and sha256. The judge checks that binding and the result; a missing, damaged, foreign or unknown
result, a promised function without a result, a wrong bound or hash, or sources that are missing, extra, reordered or
different is `promise-not-proved` with a reason, and no approval covers it. A schema 1 proof is refused when the plan has
sources. A `refused` proof is `promise-refused` with the
source, the line, the reason and what to write instead: the prover and the compiler could read that text as two programs
([promise.md](promise.md)), and no approval covers it. `proved` is information (`promise-proved`); `violated`,
`bounded` and `vacuous` are `promise-not-proved` errors with the word, the function and, for `violated`, the prover's
input. A tested head promise is information with the word `tested` (`promise-tested`); one proved at the merge base and only
tested at the head is `promise-weakened` with half `prove`, like a smaller bound.

Each side's comparison bound is its declared unwind bound, or `16` (`PROMISE_COMPARE_UNWIND`) when that side has no proof.
A comparison result must name exactly that bound for each side. When the preprocessed texts and the comparison bounds are
equal, nothing is compared, no finding is reported, and no comparison result is needed. When the text differs, whether
either side is proved or only tested, a valid `promise-compare/1` result is required, else `promise-not-compared`; a
different comparison bound also requires one, except that dropping proof for the same text is reported as half `prove`.
`promise-weakened` names in `half` what became weaker: `requires`,
`ensures`, `run` or `draw` (another text of it or of what it calls), `unwind` or `prove`. A result binds `old_path`, `new_path`, `old_sha256` and `new_sha256` to the preprocessed texts, and a result with verdict
`weakened` while both text hashes are equal and no comparison was needed is reported as `promise-not-compared`
(`reason: "contradiction"`). A `kept` result entry carries `stronger` (`true`, `false` or `null`); the judge accepts it and
does not judge by it, and a missing field or another kind is `damaged-result`. The judge collects all promised function names of both sides over all files. A function
promised in two files of one side is `promise-not-compared` (`reason: "duplicate-promise"`) on each such file. A function
promised at the merge base and nowhere at the head is `promise-dropped` with path, function and scope
`<old path>:<function>:<old_text_sha256>:dropped`; an approval of kind `promise-weaker` for exactly that scope makes it
information. A function promised at the head in another file must have `old_path` naming the old file it came from and a
comparison result binding both paths and both hashes; without that it is `promise-not-compared`, never `promise-new`. A
head file whose `old_path` names no old promise file in the manifest is `promise-not-compared`
(`reason: "missing-old-file"`); a promise moved to another file without `old_path` has reason `missing-old-path`, and one
whose `old_path` names a different old file has reason `other-old-file`. At the end the judge checks that every function
promised at the merge base has a `kept`, `weakened`, `undecided`, `not-compared` or `dropped` disposition, or lies in a file
whose texts and comparison bounds are equal; otherwise it reports `promise-not-compared` (`reason: "not-judged"`). A
manifest needs schema 1 and a `files` array; a missing or non-array `files` is an internal error. Only an empty `files`
array yields exactly one `nothing-to-judge` information finding. Rules: `promise-weakened`, `promise-not-proved`, `promise-refused`,
`promise-dropped`, `promise-undecided`, `promise-not-compared`; `promise-kept`, `promise-new`, `promise-proved`,
`promise-tested` and `nothing-to-judge` are informational. An approval of kind `promise-weaker` and scope
`<path>:<function>:<old_text_sha256>:<old_unwind>:<new_text_sha256>:<new_unwind>` covers `promise-weakened` and
`promise-undecided` for exactly that step, never `promise-not-compared`, `promise-not-proved` or `promise-refused`; the finding prints the
scope in `scope`. The scope names both sides as they are: each bound is its number or `none`, so an old bound remains when
the head has no proof; for a moved promise the scope names the head path, the old text hash and the head text hash. The
scope names both sides so an approval cannot cover a later step that ends at the same new text or bound. To move a promise
between two files that both remain, remove it in one change with approval for the dropped promise, then add it in a later
change.

### `promise-callers --manifest M.json [--root DIR] [--out F]`
Judges the `promise-module-callers/2` results of the modules in a plan (`plan` role, a JSON file with `schema` 3, `exports` and
`modules`, each module naming `module`, `files`, `promises`, `sources` and `result` or `null`, or `module`, `promises` and `unread`) and the `results` directory that holds
them. Each module of the plan must have exactly one result; a result must name only callers, files, promises and
sources of its plan and its counts must agree with its entries. Missing, damaged, doubled, foreign or unknown results
are `caller-result` errors with a `reason`. A call word `not-shown` is a `caller-not-shown` error carrying `module`,
`caller`, `function`, `file`, `line` and `input`; `undecided` is a `caller-undecided` information finding with the same
fields and `reason`; `shown` is only counted. A call that is shown under the promise of its caller (`under`) is `undecided` with reason
`own-promise` as soon as one use of that caller in any module is not shown. Each of the `exports` names a `target`, the `promises` that it links and the
`names` that it hands to code outside of the product, or no `names` when it hides none: every promise among them is a `caller-undecided` finding with reason `exported`, and a use that is not shown. Metadata carries the total counts and the undecided counts per reason.
A module that was not read is a `caller-module-unread` information finding with its `reason`, and is counted. The rule texts of this gate say how to repair each finding; no approval kind passes them. What a grade gives it is in [promise.md](promise.md), "In a grade".

### `baseline seed --product P/product.toml --check C --result R.json [--repo-sha SHA --key KEY --approvals DIR] [--reason TEXT]`
Writes the shrink-only baseline `P/baselines/C.toml` for a gate result `R.json` of check `C` (a grade's
`<work>/results/C.json`), with the measure of every entry, and its copy `P/baselines/C.versions/<sha256>.toml`; prints
the sha256 and the scope of the `ratchet` approval that signs it. With `--key` it writes that approval (signed by the
agent role, with `--reason` as its reason, by default "baseline seeded when the check landed (#35)") and prints the
`countersign` command the human runs ([baselines.md](baselines.md)).

### `baseline digest --product P/product.toml`
Prints the `baselines_sha256` a grade of the product binds (the files of `P/baselines/`), or `none` when there is no
`baselines/`; the value for `rigor verify --expect-baselines-sha` ([baselines.md](baselines.md)).

### `verdict --order O.txt --results DIR --out verdict.json`
`O.txt` lists gate ids (one per line, `[a-z0-9][a-z0-9_.-]*`). The result of gate `X` is
`DIR/X.json`; absent means `NOT_RUN`. Overall `PASS` needs a non-empty list with every gate
`PASS`. A result file that is malformed, names another gate, or whose status disagrees with its
findings is exit 2. Output: `{"core": {...}, "core_sha256": ..., "metadata": {...}}`. `core`
holds, per gate, id, status, findings count and the sha256 of its canonical findings, so the
hash commits to the findings. `metadata` (gate metadata, paths, unlisted result files) is not
hashed.

### `sim --results DIR --policy P.toml --facts DIR [--salt FILE] [--salt-id H] [--spec S.toml] [--applicability T.json] [--regressions R.json] [--tier merge|nightly] [--out F]`
The verdict on the whole-app simulation runs of a product (T2G2, P330 §1.8; run by `rigor grade` as the gate `sim`). It
recomputes what it can (seeds from the salt and the world hash, the budget from the policy and the tier, what each
invariant, fault, screen and counter must show from the spec) and trusts nothing the runner says about itself. Findings,
fields and the malformed-input rules (exit 2) are in [sim.md](sim.md) "The judge: `rigor sim`".

### `oracle [--bundle DIR] --results DIR [--policy P.toml] [--normalise N.toml] [--excluded E.toml] [--out F]`
The verdict on the byte-identical replay of the hidden Rust traces (T2G7, P330 §3.4; run by `rigor grade` as the gate `oracle`).
`--bundle` is the oracle bundle (`oracle.toml` + `files/`, the witness bundle's format family), `--results` the replayer's output,
one `<trace id>.trace` per replayed trace. It parses the output itself and finds the first difference itself (`trace_first_diff`):
`oracle-divergence` (trace, step, line, byte), `oracle-no-settle`, `oracle-bundle-missing`, `oracle-count-short`,
`oracle-excluded-grew`. Without `--bundle` only the policy is judged: `oracle-bundle-missing` when it has
`required = true`, else no finding (the gate in a grade says `no-oracle`). Findings carry ids and positions only, never trace text. A malformed bundle, trace, table or result is
exit 2; keys, formats and the exact semantics are in [oracle.md](oracle.md).

### `gitfacts --repo R --base B --head H [--product P/product.toml] --dir D`
What a grade learns from the product's history, read once into the new directory D (`gitfacts.json` and `blobs/`;
`docs/grade.md`, "Git facts and resolved approvals"). With `--product`, also the blobs of every file its layout copies
and the merge-base files of its frozen interfaces. Exit 0, or 2 on any git error.

### `approvals resolve --repo R --head H --approvals DIR [--allowed-signers F] [--human-signers F] --out F`
Verifies the approvals for head H once and writes `approvals.resolved.json` (`valid`, the `forged-approval`
`problems`, `error`). Exit 0; exit 2 when verifying raised an internal error, which the written document then holds.

### `judge GATE --inputs MANIFEST --out RESULT [--root DIR] [--output NAME=PATH]`
One gate's judge over a manifest of its input files ([judges.md](judges.md)), for every gate but `clone`,
`assemble` and `toolchain`. The manifest names a path (or null) for each role of the judge; relative paths are taken
from `--root`. `--output table=PATH` writes the applicability table. Exit 0 PASS, 1 FAIL (and 1 with no result file for
NOT_RUN), 2 internal error (an `internal-error` result for the gate). `rigor grade` writes every
manifest it judged under `<work>/judges/`, so a gate can be judged again from them.

### `explain RULE [RULE ...]` or `explain --result RESULT`
Prints what a rule means and how to repair a finding of it, or that for every rule found in a result file or a directory of
results, errors first ([explain.md](explain.md)). An unknown rule is exit 2. It judges nothing and changes no result.

### `promises --base REV --head REV [--repo DIR] [--out FILE] [--result FILE] [--compared FILE] [--markdown FILE]`
Shows promises that changed between two git revisions without needing a checkout or writing into the repository. A promise
is a function name `NAME` for which a `.c` file in a directory named `promises` holds `PROMISE(NAME)`; its text is the
definitions of `NAME_requires` and `NAME_ensures` as read by the gate's lexer with comments removed and blank runs folded, so
a pure change of layout is no change. The lines are printed as the source writes them, with their own spaces and line breaks
and without comments; a text comparison is still on the tokens. Only bytes that are not printable (control bytes, invalid
UTF-8 and characters that change direction) are escaped, as `\t`, `\n`, `\r`, `\xHH` or `\uHHHH`, and a backslash is
printed as it is. Paths, names and callers are printed without quotes. Each changed promise is reported once, ordered by path
and then name, as `new`, `removed`, `changed`, or `helper-changed` (when its own text is unchanged but another definition or
include of its file, or another file in the same `promises` directory, changed); unchanged promises are only counted. For
`new`, `removed` and `changed`, the old and new text are printed with `-` and `+` prefixes. After each changed promise a
`callers:` line lists the head packages that have a `BUCK` file and whose `.c`, `.h` or `.inc` files outside `promises`
directories use the function's name as an identifier followed by `(`; the gate's lexer ignores comments and strings, the
module that defines the promise is left out, and callers are found by name, not by type. A static function of the same name
counts too, and a call through a pointer does not. At most 20 packages are listed in the text, followed by the total when
there are more; the JSON lists all of them.
With `--result FILE`, the result of `rigor judge promise-weaker`: `changed` and `helper-changed` take the worst of
`weaker`, `undecided`, `changed` (from `promise-not-compared`) and `kept`, with the reason of a `promise-not-compared`
finding printed beside the winning word. `promise-weakened`, `promise-undecided` and `promise-dropped` say `approved` when
their severity is `info` and `not approved` when it is `error`; a removed promise whose `promise-dropped` finding has
severity says `approved` or `not approved` after `removed`. `promise-proved` and `promise-tested` change no word;
`promise-not-proved` keeps the word and adds `not proved` with its reason. The judge cannot tell `stronger` from `kept` yet,
so `kept` is printed. A result that is not a `promise-weaker` result, names another promise than the ones shown, or names a
rule the command does not know is refused, exit 2. A result whose metadata does not carry the `files` array of the promise
file hashes it judged ends with the line `result not bound to these commits`; a result whose `files` array names other
blobs is refused. With `--compared FILE`, where FILE is the `promises.json` manifest of a grade, `changed` and
`helper-changed` become `kept`, `stronger`, `weaker` or `undecided` only from a promise result whose manifest file entry
names the two source digests of the blobs at base and head and whose compare result binds both paths and both text digests.
A pair the manifest does not hold, or whose digests differ, stays `changed`. A damaged manifest or result is exit 2 with
the reason. Without `--result` or `--compared` the status words stay as above. With no changed promise, nothing is
printed and the exit code is 0; `--markdown` writes an empty file, and `--out` still writes canonical JSON (`schema`:
`"promises/1"`, sorted keys, with all callers of each promise). `--markdown FILE` writes the same report for a hosted
check: a heading per promise with its word, old and new text in a code fence longer than any backtick run in the text or
path, tabs shown as spaces, and its callers. A hosted check appends the file to its step summary as a file with:
`cat FILE >> "$GITHUB_STEP_SUMMARY"`. A wrong option or revision is exit 2.

### `approve --kind K --scope S --reason TEXT --repo-sha SHA --key KEYFILE --out DIR`
Writes `DIR/<sha256>.json` (canonical JSON of kind, scope, reason, repo_sha; named by the hash of
its bytes) and `DIR/<sha256>.json.sig` made with `ssh-keygen -Y sign -n c-rigor-gate` over the bytes that approve wrote, given on its standard input, not over the file by its path (#450). Before writing the `.sig`, approve verifies it with `ssh-keygen -Y verify` against the public key of `--key`, over the same bytes. If it does not verify, approve writes no `.sig`, removes the JSON and ends with exit 2: an exit of 0 from ssh-keygen is not taken as a signature on its own.

### `countersign --approval DIR/<sha256>.json --key KEYFILE`
Writes `DIR/<sha256>.json.human.sig`, the human countersignature (#270): `ssh-keygen -Y sign -n c-rigor-gate-human`
over the approval's exact bytes. Run by the owner with the key listed in `gate/human_signers`. It refuses a file that is
not named by the sha256 of its bytes (exit 2) and writes nothing when ssh-keygen fails.

## Approvals
Kinds: `suppression`, `test-removal`, `ratchet`, `equivalent-mutant`, `witness-equivalent-mutant`, `catalog-removal`, `catalog-move`, `promise-weaker`; each loosens a check,
so each also needs a human countersignature (below). Approvals live in a directory outside the
product repo (`--approvals`); `--allowed-signers` defaults to `gate/allowed_signers`, which the
owner fills with `<principal> namespaces="c-rigor-gate" <public key>` lines. The driver must never
point `--allowed-signers` or `--approvals` at anything the product controls.

An approval counts only if all hold: the file name is the sha256 of its bytes; its signature
verifies (`ssh-keygen -Y find-principals` then `-Y verify`, namespace `c-rigor-gate`) against
`allowed_signers`; the JSON has exactly the four keys with valid values; a kind that loosens a check has a valid
human countersignature (below); `repo_sha` exists and is an ancestor of (or equal to) the graded head; and kind and
scope match exactly.

Anything else in the approvals directory (unsigned, badly signed, wrong namespace or signer,
tampered, malformed, orphan signature, stray file) is a `forged-approval` error finding (with a
`reason`), whether or not it was needed. An approval that is validly signed but for a commit that
is not an ancestor is simply not applicable, and the violation it was meant to cover still fails.
A file named like an approval (`<64 hex>.json` or `.json.sig`) anywhere in the graded tree is an
`approval-in-repo` finding.
Gates that take `--approvals` need `--repo` and `--head` (for the ancestry check); the run is exit 2
without them. Existence of ssh-keygen is only required when the approvals directory is non-empty.

### Human signatures (`gate/human_signers`, #270)
An approval of a kind that loosens a check needs, besides its signature, a **human countersignature**
`<sha256>.json.human.sig`: an SSH signature over the same bytes in the namespace `c-rigor-gate-human` by a principal of
the human signers file. Every kind that exists loosens a check (`suppression`, `test-removal`, `ratchet`,
`equivalent-mutant`, `witness-equivalent-mutant`, `catalog-removal`, `catalog-move`, `promise-weaker`), and a kind added later needs a human too. Agent roles (the principals of
`allowed_signers`) sign tightening only. The rule is always on, in every gate that reads approvals and in `rigor grade`.

The file has the `allowed_signers` format, one human per line, `<principal> namespaces="c-rigor-gate-human" ssh-ed25519
<base64 key>`, and `#` comment lines. `--human-signers FILE` (accepted wherever `--approvals` is) defaults to
`gate/human_signers`; `rigor grade` has no such flag and always reads the gate's own file: it copies it to
`<work>/inputs/human_signers` before any gate runs, like `allowed_signers` (T071, docs/grade.md), and every step that
loads approvals reads only the copy. `gate_sha` and `gate_clean` bind its content; the verdict has no key of its own
for it. The shipped file lists one **interim** principal, `interim-claude`: a key the owner authorised the lead Claude session
to hold (2026-11-30) until he reviews its signatures and replaces it with his own. Its private half is never in the repository. A standalone gate reads the file only when the approvals directory is non-empty
(`rigor grade` always copies it); it is exit 2 if it is missing, if a line has another form or another namespace, or if one of its keys is also in `allowed_signers` (a human
key is distinct from every agent identity).

An approval that passed every check above is still a `forged-approval` finding when:

| `reason` | the countersignature |
|---|---|
| `human-signature-missing` | does not exist (the approval is signed only by the agent role) |
| `signer-role-insufficient` | is a valid `c-rigor-gate-human` signature over the approval, made by a key of `allowed_signers`: the agent role signed both |
| `human-signature-rejected` | verifies for no principal of the human signers file: an unknown key, another namespace, other bytes, garbage |

A `.human.sig` without its `.json` is an `orphan-signature`, and a file named like one in the graded tree is an
`approval-in-repo` finding. The check shows that a listed human key signed, not that the human reviewed the change, nor
that the approval was right.

**Adding the owner's key.** From the public half of an ed25519 key (`~/.ssh/id_ed25519.pub`, the line
`ssh-ed25519 AAAA... comment`), append one line to `gate/human_signers`:
`printf 'owner namespaces="c-rigor-gate-human" %s\n' "$(cut -d' ' -f1,2 ~/.ssh/id_ed25519.pub)" >> gate/human_signers`.
The key must not also be in `gate/allowed_signers`. Countersign an approval with
`gate/rigor countersign --approval DIR/<sha256>.json --key ~/.ssh/id_ed25519`; for a key with a passphrase it asks for
the passphrase on the terminal (it does not use `ssh-agent`). The plain form
`ssh-keygen -Y sign -n c-rigor-gate-human -f ~/.ssh/id_ed25519 < DIR/<sha256>.json > DIR/<sha256>.json.human.sig`
works only with a key without a passphrase or one loaded in `ssh-agent`: ssh-keygen reads the approval from standard
input, so it cannot ask, fails, and leaves an empty `.human.sig` (which then counts as `human-signature-rejected`).
Never sign with the approval as a file argument: ssh-keygen would write `<sha256>.json.sig` and replace the agent's
signature.

## Known limits
- Pattern scanning is a line regex. Line splices (a backslash-newline inside a token) and macro
  token-pasting evade it. The gate `semantic-suppressions` reads the preprocessed source and the object
  symbols instead ([product-checks.md](product-checks.md); canaries `line-splice`, `pragma-splice`,
  `attribute-paste`); do not try to solve that with more regexes.
- `symlink` and `submodule` changes are refused outright rather than judged by target.
- Scope strings for `suppression` approvals pin a line number, so they go stale when lines move.

