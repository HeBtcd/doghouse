# blackbox-arena

5-library composed headless Blackbox game simulation proof in **C# (`net8.0`, zero `UnityEngine`, `TreatWarningsAsErrors=true`)** and **C++20 (CMake/MSVC `/W4 /WX /permissive-`, zero UE deps)**.

## Composed Libraries
- `dog-fold/runtime`: `ILinearSim` / `TDogLinearSim`, `FlatSnapshot` / `FDogFlatSnapshot`, `Run.Synctest` / `DogSynctest`, `RingWindow` / `TDogRingWindow`, `LayerWindow` / `TDogLayerWindow`, `Reconciler` / `TDogReconciler`
- `dynamics`: second-order camera smoothing driven via `LayerWindow` outside `State`
- `cadence`: multi-stage `dash_slash` (`windup -> active -> recovery`), cooldowns, input buffer, periodic burn DOT, parent-child channel interrupt cascade on stun
- `ledger`: formula VM + modifier slot aggregation, hierarchical tag bitsets (`Status.Debuff.Stun`), bounded intent pipeline (armor mitigation + thorns reflection + transition cues)
- `blackbox-spatial`: BVH static arena (floor, stairs, wall pillar, door leaf), KCC collide-and-slide, `AreaMask` door switch NavMesh A*+Funnel re-routing without re-baking, ORCA crowd avoidance

## Run
```powershell
dotnet run --project csharp/tests/BlackboxArena.Tests.csproj -c Release

cmake -S cpp -B cpp/build
cmake --build cpp/build --config Release
ctest --test-dir cpp/build -C Release --output-on-failure
```
