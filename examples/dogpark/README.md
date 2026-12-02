# Dogpark — Composed Pure-Functional Arena Library Example

Deterministic arena simulation library modules composing `dog-fold` (`Dog.Sim` / `DogSim.h`, `Dog.Reconcile` / `DogReconcile.h`) with the sibling `dynamics` second-order spring-damper library across **C# (.NET 8)** (`examples/dogpark/csharp/src/`) and **C++20** (`examples/dogpark/cpp/src/`). No standalone test or parity runner binary lives under `examples/dogpark/`.

## Sibling Setup

Ensure `dynamics` is cloned beside `doghouse`:

```powershell
powershell -ExecutionPolicy Bypass -File examples/dogpark/setup.ps1
```

## Library Modules

- **Host Algebraic State & Rules (`ArenaSim.cs` / `arena_sim.hpp`, `ArenaTypes.cs` / `arena_types.hpp`)**: `ComboPhase` transitions (`Idle -> Windup -> Active -> Recover -> Cooldown`), buffered input windows, periodic `aura` pulse ticks, `ArenaData` tick budgets, and `1e-6` state `ComputeChecksum`.
- **`dynamics` (`DynamicsDef`, `DynamicsFilter`, `DynamicsRest`, `DynamicsPrecision`)**: spring-damper smoothing inside `ArenaState` and `LayerWindow` camera projection (`ArenaCameraLayer` / `FArenaCameraLayer` in `ArenaView.cs` / `arena_view.hpp`).
- **`dog-fold` (`Reconciler`, `ArenaSync` / `DogReconcile.h`)**: deterministic slot/pool reconciliation and capture-readiness helpers (`IsCaptureReady`).

## Build

### C# (.NET 8, `TreatWarningsAsErrors=true`)

```powershell
dotnet build examples/dogpark/csharp/Dogpark.sln -c Release --no-incremental
```

### C++20 header-only composition (CMake interface target)

```powershell
cmake -S examples/dogpark/cpp -B examples/dogpark/cpp/build
```
