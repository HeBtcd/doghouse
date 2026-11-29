# Dogpark — Composed Pure-Functional Arena Example

End-to-end deterministic arena simulation composing `dog-fold` (`Dog.Sim` / `DogSim.h`, `Dog.Reconcile` / `DogReconcile.h`) with the `dynamics` second-order spring-damper library and pure host-language algebraic types across **C# (.NET 8)** and **C++20** (verified deterministic parity on `1e-6` quantized state checksum).

## Sibling Setup

Ensure `dynamics` is cloned beside `doghouse`:

```powershell
powershell -ExecutionPolicy Bypass -File examples/dogpark/setup.ps1
```

## Composed Systems

1. **Host Algebraic State & Formulas (`ArenaSim.cs` / `arena_sim.hpp`)**:
   - Pure total `ComboPhase` transitions (`Idle -> Windup -> Active -> Recover -> Cooldown`), buffered `attack` / `channel` input windows, periodic `aura` pulse ticks, and channel barrier cancellation driven entirely by `ArenaData` tick budgets.
   - Pure host-language stat & damage evaluation (additive flat bonus, multiplicative scaling, armor mitigation, ceiling clamp) with zero runtime bytecode VMs or ambient IDs.
   - Pure `ArenaData`-parameterized 2D bounds and doorway gate constraints.
2. **`dynamics` (`DynamicsDef`, `DynamicsFilter`, `DynamicsRest`, `DynamicsPrecision`)**:
   - Closed-form spring-damper smoothing inside `ArenaState` and inside a bounded `LayerWindow` camera projection (`ArenaCameraLayer` / `FArenaCameraLayer`).
3. **`dog-fold** (`FlatSnapshot`, `Synctest`, `Seek`, generic `Reconciler<TKey, TAsset, THandle, TInstance>`)**:
   - Passing midpoint `FlatSnapshot` `Synctest` and intentional midpoint-corruption negative detection.
   - `Seek` vs `Prefix` determinism and external `ArenaData` parameter override sensitivity.
   - 3-state zero-string `Reconciler<SlotKey, AssetKind, int, int>` seek-cancel, stale completion rejection, pool reuse, `FailLoad`, `FlushReleases`, and `IsCaptureReady` (`PendingLoads == 0`) capture fence.

## Build & Run

### C# (.NET 8, `TreatWarningsAsErrors=true`)

```powershell
dotnet build examples/dogpark/csharp/Dogpark.sln -c Release --no-incremental
```

### C++20 header-only composition (CMake interface target)

```powershell
cmake -S examples/dogpark/cpp -B examples/dogpark/cpp/build
```
