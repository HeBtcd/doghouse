---
name: dog
description: Authoritative overview of the doghouse deterministic gameplay simulation toolchain (dog-fold, dog-play, fisher, assay), optional external lambda-ray/okdiff tools, the dogpark dynamics example, dog-bark library gate, engine roles, and end-to-end verification workflow.
---

# Doghouse Toolchain

`doghouse` is a deterministic, pure-functional game simulation, verification, and engine-shell workspace. All gameplay rules live inside a side-effect-free simulation core (`Init`, `Step`, `Clone`, external `dog.data`), while engines and tools wrap that core as thin imperative shells.

## Repository Map

### Core Toolchain Components (`doghouse/`)

| Component | Entry / Key Files | Responsibility |
| --- | --- | --- |
| `dog-fold` | `ts/core/src/{ecs/ecs.ts,sim/sim.ts,sim/hash.ts,depot/data.ts}`, `ts/serve/{cli.mjs,main.ts,host.ts,walk.ts,behavior.ts,bisect.ts}`, `ts/contracts/{dog.data,dog.game,dog.log}.schema.json`, `csharp/unity/Dog.*.cs`, `cpp/ue/Dog*.h`, `cpp/ue-shim/`, `proofs/` | The deterministic simulation core in every host language: pure-functional TypeScript ECS/sim runner, `dog.game` NDJSON stdio & TCP host (`serve`, `watch`, `diff`, `walk`), batch multi-log `behavior` reports, local git-worktree `bisect`, checkpointed `seek`, `slice`, `snapshot`/`restore`, reload, `assay` state-divergence tree builder, plus engine-side C#/C++ contracts (`CheckpointLog` / `TDogCheckpointLog`, bounded projection windows, generic key/asset reconciler, `CaptureFence` / AOV / `CropRect` / `FrameTelemetry`, zero-dependency `dog.game` TCP/NDJSON bridge with `frame` when `RenderFrame` is supplied, hot-reload refold) and Lean 4 formal proofs (`DogCore/{Log,Reconciler,Synctest,AxiomGate,Oracle}.lean`). |
| `dog-play` | `bin/dog-play.mjs`, `src/{cli.ts,fuzz.ts,explore.ts,tree.ts}`, `contracts/dog-play.reports.schema.json` | Seeded assertion/crash hunting & delta-debugging minimizer (`fuzz`) and fixed `dog.log` `dog.data` parameter sweeps (`sweep`). |
| `fisher` | `src/cli.ts`, `src/{measure.ts,diff.ts,walk.ts,stats.ts}` | Per-tick timing profiler (`measure`, `record`, `floor`, `diff`, `walk`) enforcing `residual_ns = total_ns - sum(parts)` closure and split-half permutation noise floors. |
| `assay` | `assay/{assay.ts,cli.ts}` | In-repo zero-dependency TypeScript `StateTree` generator (`diff`, `snapshot`), validator (`validate`), tree combiner (`merge --prefix`), attestation scaffolder (`skeleton`), and verifier (`check`, `hook`). |

### Optional External Tools

| Component | Entry / Key Files | Responsibility |
| --- | --- | --- |
| `lambda-ray` (optional, external) | `lambda-ray` executable resolved from `PATH` or an npm/exec installation | Static AST effect & purity observer (`ray`) and architectural red-light gate (`--gate strict-sim` / `--gate strict-sim-allowlist` / `policy.json`) across TS/JS, C#, C++, and Rust. It is not vendored in `doghouse` and is not required for `npm test`. |
| `okdiff` (optional, external) | `okdiff` executable resolved from `PATH` | Zero-dependency SIMD Oklab / YIQ PNG measurement CLI and `--server` NDJSON host (`--json`, `-c/--crop <x1:y1-x2:y2>`, `--delta-bin`, `--delta-map`, `--aa`, `--ignore`). It is not vendored in `doghouse` and is not required for `npm test`. |

### Sibling Pure-Math & Admission Gate

- **`dynamics` example dependency** (`examples/dogpark/`): The optional dogpark example composes `dog-fold` with the separate `dynamics` repository. It is outside the default `npm test` verification path; `examples/dogpark/setup.ps1` can clone that sibling when explicitly building the example.
- **Host functions & external wheels**: State machines and formula graphs compile AOT as pure host functions/ADTs; larger physics, collision, or navigation needs are gated through [dog-bark](../dog-bark/SKILL.md) (e.g., deterministic Jolt, Parry, Box2D v3, Recast/Detour, RVO2).

---

## Core Architectural Roles

### 1. Linear Simulation Core (`ILinearSim` / `TDogLinearSim`)

Simulation cores are deterministic pure step functions over explicit state, command spans, and readonly external configuration:

- **C# (`Dog.Sim`)**:
  - `ILinearSim<TState, TCommand, TData>`: `int StepsPerSecond { get; }`, `TState Init(in TData data)`, `void Step(ref TState state, ReadOnlySpan<TCommand> commands, in TData data)`, `TState Clone(in TState state)`. (Also `ILinearSim<TState, TCommand>` + `LinearSimUnitAdapter<TState, TCommand>` for `Unit` data.)
  - `Log<TCommand>`: 64-tick chunked persistent structural log (`Log<T>.Empty`, `Append`, `AppendSpan`, `Prefix`, `HeadSpan`, `TickSpan`).
  - `CheckpointLog<TState, TCommand>`: configurable checkpoint stride (default `64`) for O(stride) direct `Seek`, `Truncate`/`Rewind`, and `Rebuild` across hot-reloaded `TData`.
  - `Run.Seek`, `Run.Synctest`, `FlatSnapshot.Write` / `FlatSnapshot.Read`.
- **C++20 (`DogSim.h`)**:
  - `TDogLinearSim<FState, FCommand, FData = FDogUnit>` with `Init`, `Step`, `Clone`, inspected via `TDogSimTraits<TSim>`.
  - `TDogLog<FCommand>`: 64-tick chunked persistent structural tick log (`Append`, `Prefix`, `At`, `ForEachTick`, `Fold`).
  - `TDogCheckpointLog<FState, FCommand>`: configurable checkpoint stride (default `64`) wired into `DogSeek` and `TDogPlayer`.
  - `DogSeek`, `DogSynctest`, `FDogFlatSnapshot::Write` / `FDogFlatSnapshot::Read`.
- **TypeScript (`dog-fold/ts/core/src/sim/sim.ts`)**:
  - `Sim<S, C, D>`: `stepsPerSecond`, `init`, `step(state, commands, data)`.
  - `seek`, `synctest`, `synctestEvery` (enforcing `Object.freeze` immutability and guarding against `Math.random`, `Date.now`, `performance.now`).

`Synctest` / `DogSynctest` verifies determinism and snapshot round-trip parity: runs two direct paths in parallel, serializes state at midpoint `Log.Count / 2` (or every `stride` ticks), deserializes, and asserts exact state equality through the remainder of the log.

### 2. Bounded Projection Windows (`RingWindow` / `LayerWindow`)

Presentation and camera/telemetry filters consume bounded recent history without mutating simulation state:

- **C#**: `ILayer<TMemory, TInput, TOutput>`, `RingWindow<T>`, `LayerWindow<TMemory, TInput, TOutput>` (`Push`, `Clear`, `Eval` via `Run.View`).
- **C++20**: `TDogLayer<FMemory, FInput, FOutput>`, `TDogRingWindow<T>`, `TDogLayerWindow<TLayer>` (`Push`, `Clear`, `Eval` via `DogView`).
- **TypeScript**: `Layer<M, I, O>`, `foldLayer`, `windowed`, `contramap`, `andThen`.

### 3. Asset Reconciliation, 3D Capture Fence & Live Engine Bridge (`Reconciler`, `CaptureFence`, `DogBridge`)

Bridges pure caller-keyed desired assets (`DesiredAsset<TKey, TAsset>` / `TDogDesiredAsset<TKey, TAsset>`) from a sought/projected simulation state to async engine asset loads, 3D visual capture readiness, and `dog.game` NDJSON/TCP control:

- **3-State Slots (`SlotState` / `EDogSlotState`)**: `Loading`, `Ready`, `Releasing`.
- **Seek-Safe Cancellation**: changing desired asset or dropping a key while `Loading` cancels the handle (`cancelLoad` / `CancelLoad`) and rejects any late `CompleteLoad` callback (returning stale late instances to pool).
- **Pool Reuse & Deferred Release**: `tryAcquireFromPool` / `TryAcquireFromPool` satisfies desired assets immediately as `Ready`; with `deferRelease = true` (`bDeferRelease = true`), removed `Ready` slots transition to `Releasing` and revive back to `Ready` without re-loading if desired again before `CompleteRelease` / `FlushReleases`.
- **3D Capture Harness & Real Engine Hooks (`Dog.Capture.cs`, `Dog.UnityCapture.cs` / `DogCapture.h`, `DogView.h`)**:
  - `CaptureFence` / `FDogCaptureFence` tracks `PendingAssets`, `PendingMips`, `PendingShaders`, and `TemporalWarmupRemaining`, exposing `CaptureReadiness` (`IsSettled`, `BlockingFlags`).
  - Unity 6 (`Dog.UnityCapture.cs`): `UnityCaptureProbe` (polls `Reconciler.PendingLoads` + `Texture.streamingTextureLoadingCount`), `UnityTelemetryProbe` (`Unity.Profiling.ProfilerRecorder` + `Stopwatch`), `UnityCaptureRig` (`Camera.cullingMask`, `HiddenKeys`, `Depth` / `Linear` / `Normal` / `Color` / `Ui` / `Gameplay` built-in modes — the other AOV layers fail closed with explicit `unsupported` errors unless replacement shaders/overrides are supplied, plus `CropRect` PNG output), and `SimShellBridge<TState, TCommand, TData>`.
  - Unreal Engine 5 (`DogView.h`): `DogPollCaptureFence` (`IStreamingManager` texture streaming + `FShaderPipelineCache`), `DogApplyCaptureLayer` (`FEngineShowFlags` / `r.BufferVisualizationMode`), `DogPollFrameTelemetry` (`GNumDrawCallsRHI`, `GNumPrimitivesDrawnRHI`, `FPlatformMemory`, `FPlatformTime`), and `TDogPlayerBridge<TSim>` (its `RenderUeFrame` updates `FEngineShowFlags` and writes `manifest.json` + telemetry; scene PNG rendering is supplied by an explicit host `FrameSource`; the header serializes/crops real pixels, applies registered hidden-key callbacks and engine show-flag selection, and must be validated in a live UE host for actual viewport passes).
  - `CaptureRequest` / `FDogCaptureRequest` configures AOV `CaptureLayer` / `EDogCaptureLayer` (`Color`, `Ui`, `Gameplay`, `Albedo`, `Normal`, `Roughness`, `Depth`, `Linear`, `Overdraw`, `Collider`, `Id`, `Emission`), `HiddenKeys`, `CropRect` / `FDogCropRect`, `RequireSettled`, and `FrameTelemetry` / `FDogFrameTelemetry` (`Tick`, `DrawCalls`, `SetPassCalls`, `Triangles`, `VramBytes`, `FrameTimeNs`, `Settled`).
- **Live Engine Bridge (`Dog.Bridge.cs` / `DogBridge.h`)**: zero-dependency TCP/stream `dog.game` NDJSON host (`DogBridgeSession` + `DogTcpServer` / `TDogBridgeSession` + `FDogTcpServer`) handling `hello`, `reset`, `step`, `run`, `seek`, `snapshot`, `restore`, `state`, `assert`, `frame` (only advertised/enabled when `RenderFrame` is supplied; fails closed with `unsupported` otherwise), and `bye`.
- **Lean 4 Formal Proofs (`dog-fold/proofs/`)**: standalone Lake project proving `ChunkLog` (`Log.lean`), 3-state `Reconciler` (`Reconciler.lean`), and `Synctest`/`CheckpointLog` (`Synctest.lean`) invariants with standard axioms only (`AxiomGate.lean`, `check-proofs.ps1`) and standalone differential oracle binary (`lake exe dog-core-oracle`). The binary and proof gate are locally verified when Lean/Lake are installed; a full automated cross-language differential harness is not yet wired into `npm test`.

### 4. Engine Install Guides

- Unity integration (`Assets/Dog`): see [unity.md](unity.md) and [unity/install.ps1](unity/install.ps1).
- Unreal Engine integration (`Source/<Module>/Public`): see [ue.md](ue.md) and [ue/install.ps1](ue/install.ps1).

---

## Verification Workflow

1. **Static Purity & AST Allowlist Gate (`lambda-ray`)**:
   Resolve the external `lambda-ray` executable from `PATH` or install it according to that project, then run:
   ```sh
   lambda-ray --gate strict-sim-allowlist <rules.ts|rules.cs|rules.cpp|rules.rs>
   lambda-ray --gate strict-sim <rules.ts|rules.cs|rules.cpp|rules.rs>
   lambda-ray <rules.ts|rules.cs|rules.cpp|rules.rs> --json
   ```
   `--gate strict-sim` exits `0` on pure rules and `1` (`file:line:col [rule] msg`) on classes, inheritance, polymorphism, reflection, unsafe, eval, dynamic blackboards, global/module/closure writes, `suspends`, impure calls/reads, comments, forbidden imports, or bloat ceilings. `--gate strict-sim-allowlist` additionally enforces 4-language AST `syntaxAllowlist` (`[disallowed-syntax]`) and `allowedExternalCalls` (`[disallowed-external-call]`) across TS/JS, C#, C++, and Rust (or pass a custom `policy.json`).
2. **Protocol & Divergence (`dog-fold`)**:
   - Serve over NDJSON or TCP: `node dog-fold/ts/serve/cli.mjs serve --module <adapter.ts> [--tcp <port>]` (or connect directly to a live Unity/UE `DogTcpServer` / `FDogTcpServer` bridge).
   - Walk state divergence to an `assay` `StateTree`:
     ```sh
     node dog-fold/ts/serve/cli.mjs walk --a "<cmd>" --b "<cmd>" --log <log.json> [--data-b <override.json>] --out <tree.json>
     ```
   - Batch deterministic behavior over a directory or comma-list of logs:
     `node dog-fold/ts/serve/cli.mjs behavior --a "<cmd>" --b "<cmd>" --logs <dir|files,comma> --out <report.json> [--allow-divergence]`
   - Bisect a linear local git range in temporary worktrees; `{dir}` is replaced with each detached checkout:
     `node dog-fold/ts/serve/cli.mjs bisect --repo <path> --good <rev> --bad <rev> --game "<cmd with {dir}>" --log <log.json> [--assert <id> | --hash-at <tick> --expect <hash>]`
3. **Fuzz & Parameter Sweep (`dog-play`)**:
   - `node dog-play/bin/dog-play.mjs fuzz --game "<cmd>" --assert <ids> --out <log.json> --tree-out <tree.json>`
   - `node dog-play/bin/dog-play.mjs sweep --game "<cmd>" --log <log.json> --param <name> --values <v1,v2,...> --out <sweep.json> --tree-out <tree.json>`
4. **Performance Closure (`fisher`) & CPU Hotspot Sampling**:
   - `node node_modules/tsx/dist/cli.mjs fisher/src/cli.ts record --game "<cmd>" --log <log.json> --out <trace.json>`
   - `node node_modules/tsx/dist/cli.mjs fisher/src/cli.ts floor --game "<cmd>" --log <log.json>`
   - `node node_modules/tsx/dist/cli.mjs fisher/src/cli.ts diff --a <a.trace.json> --b <b.trace.json> --out <diff.json>`
   - `node node_modules/tsx/dist/cli.mjs fisher/src/cli.ts walk --a <a.trace.json> --b <b.trace.json> --ticks --out <perf.tree.json>`
   - Complementary CLI CPU hotspot sampling when `fisher` isolates a slow tick/part: use `samply record -- <native_cmd>` (C++/Rust/Zig native binaries) or `dotnet-trace collect -- <dotnet_cmd>` (.NET C#).
5. **Visual Frame Measurement (`okdiff`)**:
   - Full frame or ROI `--crop <x1:y1-x2:y2>` (0-based inclusive `[x1..x2] x [y1..y2]`):
     `okdiff <base.png> <comp.png> <diff.png> [--crop x1:y1-x2:y2] --json` (with the external `okdiff` executable on `PATH`)
   - Persistent NDJSON `--server` (`OkdiffServer`) accepts `{ base, comp, crop: { x1, y1, x2, y2 }, ... }`.
6. **Formal Core Proofs (`dog-fold/proofs`)**:
   - `powershell -NoProfile -ExecutionPolicy Bypass -File dog-fold/proofs/check-proofs.ps1`
   - `lake exe dog-core-oracle` (emits `dog-core-oracle-v1` JSON for differential checks).
7. **Tree Merge & Attestation Gate (`assay`)**:
   - `node assay/cli.ts validate <tree.json>`
   - `node assay/cli.ts merge --prefix <tree1.json> <tree2.json> > merged.tree.json`
   - `node assay/cli.ts skeleton <merged.tree.json> > attest.skeleton.json`
   - `node assay/cli.ts check <attest.json> <merged.tree.json>`
