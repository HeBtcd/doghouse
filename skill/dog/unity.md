# Dog for Unity

Installs `dog-fold/csharp/unity/` runtime and editor scripts into `<UnityProject>/Assets/Dog`.

## Installation

```powershell
powershell -ExecutionPolicy Bypass -File skill/dog/unity/install.ps1 -ProjectPath "C:\path\to\UnityProject" [-Force]
```

Installed layout inside `<UnityProject>/Assets/Dog`:

- `Dog.Sim.cs`: `ILinearSim<TState, TCommand, TData>`, `ILinearSim<TState, TCommand>`, `LinearSimUnitAdapter<TState, TCommand>`, `ILayer<TMemory, TInput, TOutput>`, `RingWindow<T>`, `LayerWindow<TMemory, TInput, TOutput>`, `FlatSnapshot`, `Log<T>`, `CheckpointLog<TState, TCommand>`, `Sync<TState>`, `Run` (`Seek`, `Synctest`, `View`, `Same`), `[SimShell]`.
- `Dog.Reconcile.cs`: `SlotState` (`Loading`, `Ready`, `Releasing`), `DesiredAsset<TKey, TAsset>`, `ReconcileSlot<TKey, TAsset, THandle, TInstance>`, `Reconciler<TKey, TAsset, THandle, TInstance>`.
- `Dog.Capture.cs`: `CaptureLayer` (`Color`, `Ui`, `Gameplay`, `Albedo`, `Normal`, `Roughness`, `Depth`, `Linear`, `Overdraw`, `Collider`, `Id`, `Emission`), `CaptureBlockerFlags`, `CaptureReadiness`, `CaptureFence`, `CropRect`, `RgbaImage`, `CaptureRequest`, `FrameTelemetry`.
- `Dog.Bridge.cs`: zero-dependency `DogJsonValue`, `DogGameBridgeAdapter<TState, TCommand, TData>`, `DogBridgeSession<TState, TCommand, TData>`, and `DogTcpServer` implementing `dog.game` over NDJSON/TCP (`hello`, `reset`, `step`, `run`, `seek`, `snapshot`, `restore`, `state`, `assert`, `frame`, `bye`).
- `Dog.Reload.cs`: `IDogCodec<TCommand>`, `ReloadState`, `ReloadReport`, `SimReload` (`PathOf(directory, name)`, `Save(directory, ...)`, `Refold(directory, ...)`).
- `Dog.Shell.cs`: `SimShellCore<TState, TCommand, TData>`, `SimShell<TState, TCommand, TData>`, `SimShell<TState, TCommand>`, `Frames` (`Cut`, `Target`, `Render`, `Read`, `Crop`, `CreateTelemetry`).
- `Dog.UnityCapture.cs`: real Unity 6 hooks — `UnityCaptureProbe` (`Reconciler.PendingLoads` + `Texture.streamingTextureLoadingCount`), `UnityTelemetryProbe` (`Unity.Profiling.ProfilerRecorder` render/memory counters + `Stopwatch`), `UnityCaptureRig` (`Camera.cullingMask` UI/Gameplay isolation, `HiddenKeys` visibility registry, `Depth` / `Linear` / `Normal` via `DepthTextureMode`, `CropRect`, PNG output; other 6 AOV layers fall back to `camera.Render()` unless custom replacement shaders/overrides are supplied), and `SimShellBridge<TState, TCommand, TData>` (`MonoBehaviour` hosting `DogTcpServer`).

## Engine Shell Usage (`Dog.Sim`)

1. Implement a pure simulation core in `ILinearSim<TState, TCommand, TData>` (keep `TState` free of Unity object references; use `unmanaged` structs if using `FlatSnapshot`), and gate pure rule files with `lambda-ray --gate strict-sim-allowlist` (or `strict-sim`).
2. Subclass `SimShell<TState, TCommand, TData>` (or `SimShell<TState, TCommand>`):
   - Override `Create()`, `LoadData()`, optional `Read(List<TCommand>)`, and `Project(TState)`.
   - `Awake()` sets `Time.fixedDeltaTime = 1f / sim.StepsPerSecond` and initializes state + `CheckpointLog<TState, TCommand>` (configurable `CheckpointStride`, default `64`).
   - `FixedUpdate()` appends pending commands to `CheckpointLog` / `Log<TCommand>`, steps `sim`, and calls `Project(state)`.
   - Use `Seek(int tick)`, `Rewind(int tick)` (safely truncating checkpoints), `ReloadData(TData newData)`, or `StartCoroutine(View(int tick, int warm))` for O(stride) deterministic seek, live data reload, and warmed visual playback (`Frames.Cut(from)` resets TAA history and aligns jitter offsets).
3. Drive async visual/audio instantiation from `Project(TState)` with `Reconciler<TKey, TAsset, THandle, TInstance>`, poll `UnityCaptureProbe` into `CaptureFence`, render supported layers/cropped PNGs via `UnityCaptureRig` (supplying replacement shaders for non-depth AOV layers if needed), and record `UnityTelemetryProbe` `FrameTelemetry` before passing cropped frames to `okdiff --crop`.
4. Expose headless or editor-live verification over TCP with `SimShellBridge<TState, TCommand, TData>` (or `DogTcpServer` + `DogBridgeSession`).

## Headless .NET 8, Unity 6 DLL & Formal Proofs Verification

- Pure logic (`Dog.Sim.cs`, `Dog.Reconcile.cs`, `Dog.Capture.cs`, `Dog.Bridge.cs`) has zero `UnityEngine` dependencies and compiles cleanly under `net8.0` with `<TreatWarningsAsErrors>true</TreatWarningsAsErrors>` (`examples/dogpark/csharp/`).
- Core `Log`, `Reconciler`, `CheckpointLog`, and `Synctest` invariants are verified in Lean 4 under `dog-fold/proofs/` (`check-proofs.ps1`; standalone `lake exe dog-core-oracle` binary, not yet wired into an automated cross-language harness), and `.NET` hotspot sampling can use `dotnet-trace collect`.
