# A small model of a module, state by state: `c_model`

A `c_model` visits **every reachable state** of a small finite model that is built on the product's real step function, and checks an
invariant in each. The verdict is `proved` only when the whole space was visited. `c_test` tries the orders somebody wrote down and
`c_sim` samples long runs of a whole application ([sim.md](sim.md)); this covers all orders of a small protocol: a lock, an order, a
retry, a lease, a link. The selftest is `selftest/model.sh`.

## The rule
```
c_model(
    name = "lock_model",
    srcs = ["lock_model.c"],     # implements model/model.h
    deps = [":lock"],            # the module under test
)
```

| Target | What it is |
|---|---|
| `<name>` | the result, built only when the verdict is `proved`: building it runs the model. It is also a test for `buck2 test` |
| `<name>_results` | the result whatever the verdict, so that a failure can be read. A model that gives no verdict does not build |
| `<name>__bin` | the program of the model: the product's sources and `gate//model:serve` |

A `c_model` is built in the release and the san mode. The macro takes no other keyword; the limits are not the product's.

## The model
`srcs` implements the functions of `model/model.h`:

| Function | What it says |
|---|---|
| `model_state_bytes` | the bytes of one state, 1 to 256, the same for every state |
| `model_action_count`, `model_action_name` | 1 to 32 kinds of action, each with its own name of `[a-z0-9_-]`, at most 47 bytes |
| `model_initial` | writes the first state |
| `model_enabled` | can this action happen in this state? |
| `model_step` | changes the state as the action does, by a call of the module under test |
| `model_invariant` | what must hold in every reachable state |
| `model_is_final` | may the protocol rest in this state for good? |

The bytes of a state are its encoding: two states are one state only when all their bytes are equal. So the state holds everything that
the next step depends on, and a struct is copied into it only when it has no padding and no pointer. Where a module takes an event and gives events,
the model's state is the module's state and what is still under way (messages, timers), and an action is "this one arrives now".

`selftest/model/lock` is a whole example.

## The verdict
The search is breadth first, in the order of the actions. The first finding in that order is the verdict, so its trace is one of the shortest.

| Verdict | When |
|---|---|
| `proved` | the queue ran empty within the limits, and none of the lines below applies |
| `violated` | a reachable state in which the invariant does not hold |
| `deadlock` | a reachable state without an enabled action that the model does not call final |
| `nondeterministic` | two executions gave two first states, two answers about one state (its invariant, its enabled actions, whether it is final), or two results of one step |
| `bounded` | a new state did not fit in the limits. Nothing is said about the rest of the space |
| `vacuous` | the whole space was visited, and it is only one state, or one of the actions never happened, or one never changed a state |

Every verdict but `proved` is red. When the program of the model ends before the search does (a signal, a failed `require`, a report of a sanitizer, a call of
`exit`), does not answer for 120 seconds, writes past the end of the state, ends with another status than 0, or leaves a process behind,
there is **no verdict** and no file: the runner ends with exit code 2 and says on stderr in which step it was and which actions lead there.

The result is one line of canonical JSON (schema `model-result/1`), the same bytes for every run and in both modes:

| Key | What it is |
|---|---|
| `verdict`, `reason`, `action` | the verdict, why (`null` when `proved`), and the action that the reason is about, or `null` |
| `states`, `steps`, `depth` | the states found, the steps taken (a state and an action; both executions together are one), and the most actions on a shortest way to a state |
| `actions` | per action, in the order of the model: `name`, `steps`, and `changed`, the steps that gave another state |
| `trace`, `state` | for `violated`, `deadlock` and `nondeterministic`: the names of the actions from the first state on, and in hexadecimal the state they lead to; for a step with two results the trace ends with that step, and the state is the one before it. Else `[]` and `null` |
| `state_bytes`, `limits`, `schema` | the bytes of a state, the limits of the runner, the schema |

## The limits
Constants of the runner (`model/search.h`): 1,048,576 states, and 64 MiB for the bytes of all states together, so a model with states of more
than 64 bytes reaches the second one first. With its tables the runner has 83 MiB of static memory, of which it touches what the states need, and the program of the model
about 1 MiB beside the module's own.

The cost, in instructions of both programs in user mode, release (`perf stat -e instructions:u`), for a grid of two counters
whose step is an addition (what is left is the cost of the search):

| States | Bytes of a state | Steps | Instructions | Largest resident memory of the runner |
|---|---|---|---|---|
| 100,000 | 8 | 200,000 | 139 million | 11.1 MiB |
| 1,048,576 | 8 | 2,097,152 | 1.47 billion | 22.4 MiB |
| 262,144 | 256 | 524,288 | 0.90 billion | 72.1 MiB |

The first model of a real module, the desk of the demo kiosk in SimpleSoftwareOrg/Simple (`systems/demo_kiosk/desk/desk`; three requests, and answers
that come late, twice, in any order and contradict each other): `proved`, 4,913 states of 11 bytes, 89,301 steps, depth 15, 123 million instructions and 8.6 MiB, most of
the instructions in the model, which writes the 2,120 bytes of the module's state for each step. With one of two checks taken out of the module it was `violated`, after 4
and after 3 actions.

## How the search works
- Whether a state was seen is decided by comparing all its bytes. A hash only chooses the slot of the table where the comparison starts.
- Every function of the model gets a fresh copy of the state. No call sees what another one did to its bytes.
- Every look at a state and every step is executed twice. The second execution of a batch of states runs in the opposite order, so something the
  model keeps between two calls meets each call after another one than before.
- There is no clock and no random number in the search. The only time limit, 120 seconds for one batch, can take the verdict away and never change it.

## Who can write the verdict
Two programs run. `gate//model:run` holds the states, the search, the limits and the result, and links no source of the product. The program of
the model links the product's sources and `gate//model:serve`, and only answers questions about states over a socket. It gets no name of the result's file, and
its standard output goes to stderr. The runner copies and checks each answer, ends the program and everything it started, and only then writes the
result. `<name>_results` runs a program only after the check that it loads nothing but glibc ([toolchain.md](toolchain.md)), and the symbolizer and
the sanitizer settings are those of a `c_test` ([ctest.md](ctest.md)).

What the program answers is the product's word, as an assert in a `c_test` is: a model that calls a wrong state good is not found out here.

## How the other checks see it
A `c_model` counts as a `c_test` wherever a check asks for the kind of a target:

- BUCK files: the label of `<name>` or of what the macro makes of it is no dep, `srcs` may be a glob of the package, and `deps` may name `gate//rt:require`,
  `gate//rt:conv` and the third-party libraries for tests ([product-checks.md](product-checks.md)).
- Facts: its kind is `c_model`. `symbols`, `semantic-suppressions`, `layering`, `decoupling`, `scopes` and `profiles` judge it by the rules for
  tests. It has no `threads` keyword, so a model that reaches a thread function is `threads-undeclared`.
- Structure facts: their kind is `c_test`, so the table for tests applies ([structure.md](structure.md)).
- `applicability`, `guards` and `mutants` do not count it: it is not product code, and it kills no mutant.

## What it does not show
- Anything outside the model: a larger capacity, a value that no action has, a fault that is no action.
- That the invariant says enough. One that is always true is `proved`.
- Something the model keeps outside the state, when both executions see the same of it. The state must hold everything.
- Liveness: that something happens in the end. A cycle that never gets anywhere is no deadlock.

## Not there yet
No step of a grade runs a `c_model`: `gate/order.txt` has none, so a grade checks the sources of a model and does not build `<name>`. A
product runs its models in its own build (`tools/buck2 build` or `test`). A step needs a list of the targets in
`rules/grade_later.bzl` (rule type `model_results`), a plan with those that did not build, a judge under `native/src` that reads the
results and demands `proved`, a line in `gate/order.txt` and in `gate/check-classes.toml`, a canary, and the rule against
removing a target that was there before. Which modules must have a model is a later decision (#858).
