# Dog for Unreal Engine (C++20)

Installs `dog-fold/cpp/ue/` headers into `<UEProject>/Source/<Module>/Public`.

## Installation

```powershell
powershell -ExecutionPolicy Bypass -File skill/dog/ue/install.ps1 -ProjectPath "<UEProject>" [-Module MyGameModule] [-Force]
```

If `-Module` is omitted and `<UEProject>/Source/` contains a single module with `<Module>.Build.cs`, the script selects it automatically.

Installed headers inside `<UEProject>/Source/<Module>/Public`:

- `DogSim.h`: `FDogUnit`, `TDogLinearSim<FState, FCommand, FData>`, `TDogSimTraits<TSim>`, `TDogLayer<FMemory, FInput, FOutput>`, `TDogRingWindow<T>`, `TDogLayerWindow<TLayer>`, `FDogFlatSnapshot`, `TDogLog<FCommand>`, `TDogCheckpointLog<FState, FCommand>`, `FDogSync`, `DogSame`, `DogSeek`, `DogSynctest`, `DogView`.
- `DogView.h`: `DogJitterPeriod()`, `DogCadence()`, `DogCut(UWorld*)`, `FDogTickView`, `DogMarkTick(UWorld*, int32)`, `DogPollCaptureFence`, `DogApplyCaptureLayer`, `DogGetBufferVisualizationMode`, `DogPollFrameTelemetry`, `FDogUeTelemetryTimer`, `TDogPlayer<TSim>`, `FDogFrame`, `FDogCapture`, `TDogPlayerBridge<TSim>`.
- `DogReconcile.h`: `EDogSlotState` (`Loading`, `Ready`, `Releasing`), `TDogDesiredAsset<TKey, TAsset>`, `TDogReconcileSlot<TKey, TAsset, THandle, TInstance>`, `TDogReconciler<TKey, TAsset, THandle, TInstance>`.
- `DogCapture.h`: `EDogCaptureLayer` (`Color`, `Ui`, `Gameplay`, `Albedo`, `Normal`, `Roughness`, `Depth`, `Linear`, `Overdraw`, `Collider`, `Id`, `Emission`), `EDogCaptureBlockers`, `FDogCaptureReadiness`, `FDogCaptureFence`, `FDogCropRect`, `FDogRgbaImage`, `FDogCaptureRequest`, `FDogFrameTelemetry`.
- `DogBridge.h`: zero-dependency `FDogJsonValue`, `TDogGameBridgeAdapter<TSim>`, `TDogBridgeSession<TSim>`, and `FDogTcpServer` implementing `dog.game` over NDJSON/TCP (`hello`, `reset`, `step`, `run`, `seek`, `snapshot`, `restore`, `state`, `assert`, `frame`, `bye`).

## Engine Shell Usage

1. Define a pure simulation struct inheriting `TDogLinearSim<FState, FCommand, FData>` (or `TDogLinearSim<FState, FCommand>` for unit data) with `Init`, `Step(FState&, TConstArrayView<FCommand>, const FData&)`, and optional `Clone`, and enforce purity/syntax allowlist rules with `lambda-ray --gate strict-sim-allowlist` (or `strict-sim`).
2. Wrap it in `TDogPlayer<TSim>` inside your Actor/Subsystem tick:
   - Enqueue inputs via `Send(Command)`.
   - Step or replay warmed windows with `Advance(World, Project)` and `View(World, Tick, Warm, Project)` (backed by `TDogCheckpointLog` and automatically invoking `DogCut(World)` and `DogMarkTick(World, Tick)` to keep TAA/TSR jitter and Lumen cadence aligned).
   - Seek or hot-reload data via `Seek(Tick)`, `Rewind(World, Tick, Project)` (truncating checkpoints safely), and `ReloadData(NewData, World, Project)`.
3. Reconcile spawned Unreal actors/components with `TDogReconciler<TKey, TAsset, THandle, TInstance>`, poll real UE5 streaming & shader state into `FDogCaptureFence` via `DogPollCaptureFence` (`IStreamingManager` + `FShaderPipelineCache`), apply `DogApplyCaptureLayer` (`FEngineShowFlags` / `r.BufferVisualizationMode`), and poll `FDogFrameTelemetry` (`DogPollFrameTelemetry`) when `Fence.IsSettled()`.
4. Expose live `dog.game` control over TCP using `TDogPlayerBridge<TSim>` and provide an explicit host `FrameSource` that returns real rendered pixels. `RenderUeFrame` applies capture show-flag selection and registered hidden-key callbacks, crops/serializes those pixels, and writes `manifest.json` + telemetry; actual viewport-pass correctness is host-gated in a live UE5 project before diffing with external `okdiff --crop`.

## Headless C++20 Verification (`ue-shim`) & Formal Proofs

`DogSim.h`, `DogReconcile.h`, `DogCapture.h`, and `DogBridge.h` compile cleanly without Unreal Engine under standard C++20 (`/W4 /WX /permissive-` on MSVC, `-Wall -Wextra -Werror` on GCC/Clang) using `dog-fold/cpp/ue-shim/` (`CoreMinimal.h`, `Templates/SharedPointer.h`, `UObject/Class.h`). See `examples/dogpark/cpp/`, `dog-fold/proofs/` (`check-proofs.ps1`; standalone `lake exe dog-core-oracle` binary, not yet wired into an automated cross-language harness), and `samply` alongside `fisher`.
