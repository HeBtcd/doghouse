---
name: dog-bark
description: "Evaluate whether a third-party or authored library belongs in a deterministic pure-functional doghouse simulation core, behind a snapshot/adapter boundary, lowered AOT at compile time, or rejected. Use when choosing a physics, collision, navigation, avoidance, statechart, formula, or math wheel, or before authoring any new runtime library."
---

# Doghouse Library Admission Gate

Every runtime library entering a deterministic simulation expands the state, determinism, and debugging surface. Inspect candidate wheels against these ordered gates; admit a runtime dependency only when no simpler host-language or compile-time mechanism suffices.

## Need: host functions and AOT before runtimes

Check mature existing wheels before authoring code (Karl Fogel, [Producing Open Source Software](https://producingoss.com/en/getting-started.html)), and keep the fewest mechanisms that span the requirement (Aquinas's razor, [Simplicity](https://plato.stanford.edu/entries/simplicity/)).

- **Lower declarative rules AOT**: statecharts, skill phases, buff durations, and attribute/damage dependency DAGs compile to host algebraic types, pure transition functions, and `fold`s (or AOT generators such as StateSmith). Reject runtime bytecode VMs, rule interpreters, tag registries, and event buses inside the simulation runtime.
- **Keep external runtime wheels to irreducible math**: admit libraries only for non-trivial numerical or geometric algorithms indexed in the [NIST GAMS](https://gams.nist.gov/) problem tree — e.g., ODEs/filtering (`I`), computational geometry & BVH (`P`), optimization/LP (`G`), or simulation/PRNG (`M`) — when multi-target determinism rejects built-in engine physics/navigation.

## Purity: Functional Core, Imperative Shell

Apply Gary Bernhardt's [Functional Core, Imperative Shell](https://www.destroyallsoftware.com/screencasts/catalog/functional-core-imperative-shell) and audit candidate entry points with `lambda-ray`:

- **Admit directly** only pure value transforms `f(state, input, data) -> state'` with zero static/global writes, zero ambient clock or PRNG calls, zero thread-local caches, and zero hidden heap mutation.
- **Isolate mutable worlds behind a boundary**: physics engines and crowd managers holding internal worlds (rigid bodies, islands, agent graphs) cannot sit naked inside `Step`. Expose only a stateless query subset (such as `Parry`'s pure geometric queries) or fence the mutable world with an explicit binary snapshot/restore hook synchronized to `FlatSnapshot`.

## Determinism: single source of truth

Require exact or declared-tolerance replay parity under `Synctest` / `DogSynctest` across midpoint snapshot round-trips (`Log.Count / 2`).

- Reject maintaining parallel hand-ported implementations of complex geometric or physics solvers across C#, C++, and TypeScript. Compile a single C99, C++20, or Rust source to native + WASM with deterministic float builds (e.g., Jolt `-DCROSS_PLATFORM_DETERMINISTIC=ON`, Box2D v3, Parry).
- Multi-language pure-value ports are permitted only for small closed-form analytical kernels (~150–250 LOC with zero external dependencies, such as `dynamics`) that verify cross-language agreement within explicit precision bounds and are simpler than crossing an FFI boundary.

## Identity: knowledge ownership without ambient IDs

Follow David Parnas's [information hiding](https://dl.acm.org/doi/10.1145/361598.361623) (one owner per design decision), Dennis & Van Horn's [unforgeable capabilities](https://dl.acm.org/doi/10.1145/365230.365252) (vs. Mark Miller's [ambient authority](https://erights.org/talks/thesis/)), E. F. Codd's [RM/T hidden surrogates](https://dl.acm.org/doi/10.1145/320107.320109), and Yaron Minsky / Alexis King's rule to make illegal states unrepresentable at boundaries:

- **Reject ambient IDs**: any library API that asks callers for `entity_id`, `body_id`, `agent_id`, `phase_id`, or `material` strings, maintains an internal entity registry, silently tie-breaks conflicts by ID order, or returns "not found" because of forgeable external keys steals identity ownership from the caller.
- **Accept structural inputs only**: pure values, contiguous slices (`Span` / `TConstArrayView`), anonymous positional indices (e.g., BVH primitive index, slot index), or caller-typed generic keys in shell adapters (`Reconciler<TKey, ...>`). Termination budgets (`maxIterations`, `resolveMore`), persistence keys, and entity lifecycles stay owned by the caller.

## Geometry: explicit coordinates, scale, and precision

Verify every numerical constant against first principles:

- **No hardcoded frame**: spatial/navigation math must accept an explicit `up` vector / orthonormal plane basis (`right`, `forward`), or operate strictly in 2D (`Vec2`) while leaving 3D ↔ 2D projection in the engine shell.
- **No unit-scale magic numbers**: tolerances, capsule extents, step offsets, and rest thresholds must either derive dimensionlessly from caller geometry or arrive explicitly via a precision parameter (such as `DynamicsPrecision(maximumError)`).
- **No silent biases**: symmetry-breaking perturbations and iteration limits must be explicit caller parameters rather than hidden constants.

## Verdict: admission classes and reference map

Classify every candidate into one of four outcomes:

| Class | Rule | Current Reference |
| --- | --- | --- |
| `Admit (Core)` | Pure, stateless, zero-ID, parameterized precision & frame, single source (or small closed-form kernel) | `dynamics` (second-order closed-form ODE) |
| `Wrap (Boundary)` | Mature single-source engine isolated behind `StateRecorder` snapshot fence, stateless query API, or shell-only projection (never naked inside `Step`) | **Jolt Physics** (`CROSS_PLATFORM_DETERMINISTIC` + `CharacterVirtual`), **Parry**, **Box2D v3**, **Recast/Detour**, **RVO2** |
| `Lower (AOT)` | Declarative graph/table lowered offline to zero-ID host pure functions | Host ADT + `switch`, pure `fold` pipelines, **StateSmith** |
| `Reject` | Ambient string/int IDs, entity registries, runtime bytecode/rule interpreters, Y-up/meter magic numbers, duplicate hand-ports | Custom GAS VMs, string-keyed phase timelines, bespoke raycast/navmesh rewrites |

### Acceptance Check

Before committing a newly admitted or wrapped library, pass both gates:
1. `lambda-ray <integration_file> --json` (external executable resolved from `PATH` or npm/exec installation) reports zero global/module `writes`, zero impure `calls`, and zero `suspends` inside `Init`/`Step`.
2. `Synctest` / `DogSynctest` passes on a scenario crossing state transitions, parameter overrides, and intentional midpoint snapshot corruption (`FirstDivergentTick == Log.Count / 2`).
