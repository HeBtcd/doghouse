#pragma once

#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <system_error>
#include <type_traits>
#include "CoreMinimal.h"
#include "DogSim.h"
#include "DogCapture.h"
#include "DogBridge.h"
#include "Camera/PlayerCameraManager.h"
#include "ContentStreaming.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMemory.h"
#include "HAL/PlatformTime.h"
#include "RHI.h"
#include "SceneView.h"
#include "SceneViewExtension.h"
#include "ShaderPipelineCache.h"
#include "ShowFlags.h"
#include "UnrealClient.h"

inline int32 DogJitterPeriod()
{
	IConsoleManager& Console = IConsoleManager::Get();
	const IConsoleVariable* Method = Console.FindConsoleVariable(TEXT("r.AntiAliasingMethod"));
	const IConsoleVariable* Samples = Console.FindConsoleVariable(TEXT("r.TemporalAASamples"));
	const IConsoleVariable* Scale = Console.FindConsoleVariable(TEXT("r.TemporalAAScaleSamples"));
	const IConsoleVariable* Percentage = Console.FindConsoleVariable(TEXT("r.ScreenPercentage"));
	const int32 Aa = Method ? Method->GetInt() : 0;
	if (Aa != 2 && Aa != 4)
	{
		return 1;
	}
	const bool bTsr = Aa == 4;
	const float Raw = Percentage ? Percentage->GetFloat() : 100.f;
	const float Fraction = Raw > 0.f && Raw < 100.f ? Raw / 100.f : 1.f;
	const int32 Requested = Samples ? Samples->GetInt() : 8;
	int32 Count = bTsr ? 8 : FMath::Clamp(Requested, 1, 255);
	if (Fraction < 1.f && (!Scale || Scale->GetInt() != 0))
	{
		Count = FMath::RoundToInt(float(Count) * FMath::Max(1.f, 1.f / (Fraction * Fraction)));
	}
	else if (Requested == 5 && !bTsr)
	{
		Count = 4;
	}
	if (bTsr)
	{
		static const uint8 Primes[] = {
			2, 3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37, 41, 43, 47, 53, 59, 61, 67, 71, 73, 79, 83, 89, 97,
			101, 103, 107, 109, 113, 127, 131, 137, 139, 149, 151, 157, 163, 167, 173, 179, 181, 191, 193, 197, 199,
			211, 223, 227, 229, 233, 239, 241, 251,
		};
		for (int32 Index = FMath::Max(4, (Count - 1) / 5); Index < UE_ARRAY_COUNT(Primes); ++Index)
		{
			if (int32(Primes[Index]) >= Count)
			{
				return Primes[Index];
			}
		}
	}
	return Count;
}

inline int32 DogCadence()
{
	int32 Cadence = 1;
	for (const TCHAR* Name : { TEXT("r.LumenScene.DirectLighting.UpdateFactor"), TEXT("r.LumenScene.Radiosity.UpdateFactor") })
	{
		const IConsoleVariable* Factor = IConsoleManager::Get().FindConsoleVariable(Name);
		const int32 Value = Factor ? FMath::Max(1, Factor->GetInt()) : 1;
		int32 A = Cadence;
		int32 B = Value;
		while (B != 0)
		{
			const int32 Rest = A % B;
			A = B;
			B = Rest;
		}
		Cadence = Cadence / A * Value;
	}
	return Cadence;
}

inline int32 DogCut(UWorld* World)
{
	int32 Cut = 0;
	if (!World)
	{
		return Cut;
	}
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* Controller = It->Get();
		if (Controller && Controller->PlayerCameraManager)
		{
			Controller->PlayerCameraManager->SetGameCameraCutThisFrame();
			++Cut;
		}
	}
	return Cut;
}

class FDogTickView : public FWorldSceneViewExtension
{
public:
	FDogTickView(const FAutoRegister& AutoRegister, UWorld* InWorld)
		: FWorldSceneViewExtension(AutoRegister, InWorld)
	{
	}

	virtual void SetupView(FSceneViewFamily& InViewFamily, FSceneView& InView) override
	{
		(void)InViewFamily;
		InView.OverrideFrameIndexValue = uint32(Tick);
	}

	UWorld* GetTarget() const
	{
		return GetWorld();
	}

	int32 Tick = 0;
};

inline void DogMarkTick(UWorld* World, int32 Tick)
{
	static TArray<TSharedRef<FDogTickView, ESPMode::ThreadSafe>> Views;
	static bool bCleanupBound = []()
	{
		FWorldDelegates::OnWorldCleanup.AddLambda([](UWorld* CleanedWorld, bool, bool)
		{
			Views.RemoveAll([CleanedWorld](const TSharedRef<FDogTickView, ESPMode::ThreadSafe>& View)
			{
				UWorld* Target = View->GetTarget();
				return Target == nullptr || Target == CleanedWorld;
			});
		});
		return true;
	}();
	(void)bCleanupBound;

	Views.RemoveAll([](const TSharedRef<FDogTickView, ESPMode::ThreadSafe>& View) { return View->GetTarget() == nullptr; });
	if (!World)
	{
		return;
	}
	TSharedRef<FDogTickView, ESPMode::ThreadSafe>* Found = Views.FindByPredicate([World](const TSharedRef<FDogTickView, ESPMode::ThreadSafe>& View) { return View->GetTarget() == World; });
	if (!Found)
	{
		constexpr int32 MaxTrackedWorlds = 16;
		if (Views.Num() >= MaxTrackedWorlds)
		{
			Views.RemoveAt(0);
		}
		Found = &Views.Add_GetRef(FSceneViewExtensions::NewExtension<FDogTickView>(World));
	}
	(*Found)->Tick = Tick;
}

inline void DogPollCaptureFence(FDogCaptureFence& Fence, int32 PendingAssets = 0, bool bStepWarmup = false)
{
	const int32 WantingMips = FMath::Max(0, IStreamingManager::Get().GetTextureStreamingManager().GetNumWantingResources());
	const int32 PendingShaders = FMath::Max(0, static_cast<int32>(FShaderPipelineCache::NumPrecompilesRemaining()));
	Fence.UpdatePending(FMath::Max(0, PendingAssets), WantingMips, PendingShaders);
	if (bStepWarmup && Fence.GetPendingAssets() == 0 && Fence.GetPendingMips() == 0 && Fence.GetPendingShaders() == 0)
	{
		Fence.StepWarmup(1);
	}
}

template <typename TKey, typename TAsset, typename THandle, typename TInstance>
inline void DogPollCaptureFence(
	FDogCaptureFence& Fence,
	const TDogReconciler<TKey, TAsset, THandle, TInstance>& Reconciler,
	bool bStepWarmup = false)
{
	DogPollCaptureFence(Fence, Reconciler.GetPendingLoads(), bStepWarmup);
}

inline const TCHAR* DogGetBufferVisualizationMode(EDogCaptureLayer Layer)
{
	switch (Layer)
	{
	case EDogCaptureLayer::Albedo: return TEXT("BaseColor");
	case EDogCaptureLayer::Normal: return TEXT("WorldNormal");
	case EDogCaptureLayer::Roughness: return TEXT("Roughness");
	case EDogCaptureLayer::Depth: return TEXT("SceneDepth");
	default: return TEXT("");
	}
}

inline void DogApplyCaptureLayer(EDogCaptureLayer Layer, FEngineShowFlags& ShowFlags)
{
	ShowFlags.SetVisualizeBuffer(false);
	ShowFlags.SetShaderComplexity(false);
	ShowFlags.SetCollision(false);
	ShowFlags.SetMaterials(true);
	ShowFlags.SetLighting(true);
	ShowFlags.SetGame(true);
	ShowFlags.SetHUD(true);

	const TCHAR* ModeName = DogGetBufferVisualizationMode(Layer);
	if (IConsoleVariable* ModeVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.BufferVisualizationMode")))
	{
		ModeVar->Set(ModeName);
	}

	switch (Layer)
	{
	case EDogCaptureLayer::Albedo:
	case EDogCaptureLayer::Normal:
	case EDogCaptureLayer::Roughness:
	case EDogCaptureLayer::Depth:
		ShowFlags.SetVisualizeBuffer(true);
		break;
	case EDogCaptureLayer::Overdraw:
		ShowFlags.SetShaderComplexity(true);
		break;
	case EDogCaptureLayer::Collider:
		ShowFlags.SetCollision(true);
		break;
	case EDogCaptureLayer::Ui:
		ShowFlags.SetGame(false);
		ShowFlags.SetMaterials(false);
		ShowFlags.SetHUD(true);
		break;
	case EDogCaptureLayer::Gameplay:
		ShowFlags.SetHUD(false);
		ShowFlags.SetGame(true);
		break;
	case EDogCaptureLayer::Emission:
		ShowFlags.SetLighting(false);
		break;
	case EDogCaptureLayer::Id:
		ShowFlags.SetLighting(false);
		ShowFlags.SetMaterials(false);
		break;
	case EDogCaptureLayer::Color:
	case EDogCaptureLayer::Linear:
	default:
		break;
	}
}

class FDogUeTelemetryTimer
{
public:
	void Begin()
	{
		StartCycles = FPlatformTime::Cycles64();
	}

	int64 ElapsedNs() const
	{
		const uint64 EndCycles = FPlatformTime::Cycles64();
		const uint64 Delta = EndCycles >= StartCycles ? (EndCycles - StartCycles) : 0ull;
		const double Seconds = FPlatformTime::ToSeconds64(Delta);
		return static_cast<int64>(Seconds * 1000000000.0);
	}

private:
	uint64 StartCycles = 0;
};

inline FDogFrameTelemetry DogPollFrameTelemetry(
	int32 Tick,
	const FDogCaptureFence& Fence,
	int64 FrameTimeNs = 0,
	int32 SetPassCalls = 0)
{
	const FPlatformMemoryStats MemStats = FPlatformMemory::GetStats();
	FDogFrameTelemetry Telemetry;
	Telemetry.Tick = Tick >= 0 ? Tick : 0;
	Telemetry.DrawCalls = static_cast<int32>(GNumDrawCallsRHI[0]);
	Telemetry.SetPassCalls = SetPassCalls >= 0 ? SetPassCalls : 0;
	Telemetry.Triangles = static_cast<int64>(GNumPrimitivesDrawnRHI[0]);
	Telemetry.VramBytes = static_cast<int64>(MemStats.UsedPhysical);
	Telemetry.FrameTimeNs = FrameTimeNs >= 0 ? FrameTimeNs : 0;
	Telemetry.bSettled = Fence.IsSettled();
	return Telemetry;
}

template <typename TSim>
class TDogPlayer
{
	DOG_SIM_SHELL

public:
	using FTraits = TDogSimTraits<TSim>;
	using FState = typename FTraits::FState;
	using FCommand = typename FTraits::FCommand;
	using FData = typename FTraits::FData;

	explicit TDogPlayer(
		const TSim& InSim = TSim(),
		int32 InCheckpointStride = TDogCheckpointLog<FState, FCommand>::DefaultStride)
		requires (std::is_same_v<FData, FDogUnit>)
		: Sim(InSim), Data{}, Checkpoints(InCheckpointStride), State(FTraits::Init(Sim, Data))
	{
		Checkpoints.Reset(Sim, State);
	}

	explicit TDogPlayer(
		const FData& InData = FData(),
		const TSim& InSim = TSim(),
		int32 InCheckpointStride = TDogCheckpointLog<FState, FCommand>::DefaultStride)
		requires (!std::is_same_v<FData, FDogUnit>)
		: Sim(InSim), Data(InData), Checkpoints(InCheckpointStride), State(FTraits::Init(Sim, Data))
	{
		Checkpoints.Reset(Sim, State);
	}

	const FState& GetState() const
	{
		return State;
	}

	const FData& GetData() const
	{
		return Data;
	}

	const TDogLog<FCommand>& GetLog() const
	{
		return Checkpoints.GetLog();
	}

	const TDogCheckpointLog<FState, FCommand>& GetCheckpoints() const
	{
		return Checkpoints;
	}

	int32 GetTick() const
	{
		return Checkpoints.Num();
	}

	bool IsViewing() const
	{
		return Viewing.IsSet();
	}

	FDogCaptureFence& GetCaptureFence()
	{
		return CaptureFence;
	}

	const FDogCaptureFence& GetCaptureFence() const
	{
		return CaptureFence;
	}

	void PollCapture(int32 PendingAssets = 0, bool bStepWarmup = false)
	{
		DogPollCaptureFence(CaptureFence, PendingAssets, bStepWarmup);
	}

	void Send(const FCommand& Command)
	{
		Pending.Add(Command);
	}

	FState Seek(int32 Tick) const
	{
		return Checkpoints.Seek(Sim, Data, Tick);
	}

	template <typename FProject>
	void Show(UWorld* World, int32 Tick, FProject&& Project) const
	{
		check(Tick >= 0 && Tick <= Checkpoints.Num());
		DogMarkTick(World, Tick);
		Project(Seek(Tick));
	}

	template <typename FProject>
	void Rewind(UWorld* World, int32 Tick, FProject&& Project)
	{
		check(Tick >= 0 && Tick <= Checkpoints.Num());
		Viewing.Reset();
		Checkpoints.Truncate(Tick);
		State = Checkpoints.Seek(Sim, Data, Tick);
		DogMarkTick(World, Tick);
		Project(State);
	}

	template <typename FProject>
	void ReloadData(const FData& NewData, UWorld* World, FProject&& Project)
	{
		Viewing.Reset();
		Data = NewData;
		State = Checkpoints.Rebuild(Sim, Data);
		DogMarkTick(World, Checkpoints.Num());
		Project(State);
	}

	template <typename FProject>
	int32 View(UWorld* World, int32 Tick, int32 Warm, FProject&& Project, int32 Period = DogJitterPeriod(), int32 Cadence = DogCadence())
	{
		check(Tick >= 0 && Tick <= Checkpoints.Num() && Warm >= 0);
		int32 From = FMath::Max(0, Tick - Warm);
		From -= From % FMath::Max(1, Period);
		const int64 Span = FMath::Max(1, Cadence);
		const int32 Hold = int32(((Phase + From - int64(GFrameCounter)) % Span + Span) % Span);
		const TDogLog<FCommand> Kept = Checkpoints.GetLog().Prefix(Tick);
		FView Next{ Kept, Checkpoints.Seek(Sim, Data, From), From, Tick, Hold };
		DogCut(World);
		DogMarkTick(World, From);
		Project(Next.Cursor);
		if (From == Tick && Hold == 0)
		{
			Viewing.Reset();
			Checkpoints.Truncate(Tick);
			State = MoveTemp(Next.Cursor);
		}
		else
		{
			Viewing = MoveTemp(Next);
		}
		return Hold + Tick - From;
	}

	template <typename FProject>
	void Advance(UWorld* World, FProject&& Project)
	{
		if (Viewing.IsSet())
		{
			FView& Current = Viewing.GetValue();
			if (Current.Hold > 0)
			{
				Current.Hold -= 1;
				DogCut(World);
				DogMarkTick(World, Current.At);
				Project(Current.Cursor);
				if (Current.Hold == 0 && Current.At >= Current.To)
				{
					Checkpoints.Truncate(Current.To);
					State = MoveTemp(Current.Cursor);
					Viewing.Reset();
				}
				return;
			}
			FTraits::Step(Sim, Current.Cursor, Current.Log.At(Current.At), Data);
			Current.At += 1;
			DogMarkTick(World, Current.At);
			Project(Current.Cursor);
			if (Current.At >= Current.To)
			{
				Checkpoints.Truncate(Current.To);
				State = MoveTemp(Current.Cursor);
				Viewing.Reset();
			}
			return;
		}
		Checkpoints.Step(Sim, State, Pending, Data);
		Pending.Reset();
		Phase = int64(GFrameCounter) - Checkpoints.Num();
		DogMarkTick(World, Checkpoints.Num());
		Project(State);
	}

private:
	struct FView
	{
		TDogLog<FCommand> Log;
		FState Cursor;
		int32 At = 0;
		int32 To = 0;
		int32 Hold = 0;
	};

	int64 Phase = 0;

	TSim Sim;
	FData Data;
	TDogCheckpointLog<FState, FCommand> Checkpoints;
	FState State;
	TArray<FCommand> Pending;
	TOptional<FView> Viewing;
	FDogCaptureFence CaptureFence;
};

template <typename TSim>
using TDogPlayerWithData = TDogPlayer<TSim>;

class FDogHiddenKeyRegistry
{
public:
	using FVisibilityHandler = TFunction<void(bool)>;

	uint64 Register(const FString& Key, FVisibilityHandler Handler)
	{
		check(!Key.IsEmpty());
		check(Handler != nullptr);
		const uint64 Id = NextId++;
		Bindings.Add(FBinding{ Id, Key, std::move(Handler) });
		return Id;
	}

	bool Unregister(uint64 Id)
	{
		return Bindings.RemoveAll([Id](const FBinding& Binding) { return Binding.Id == Id; }) > 0;
	}

	void Clear()
	{
		Bindings.Reset();
	}

	int32 Apply(const TArray<FString>& Keys, bool bHidden) const
	{
		int32 Count = 0;
		for (const FString& Key : Keys)
		{
			for (const FBinding& Binding : Bindings)
			{
				if (Binding.Key == Key)
				{
					Binding.Apply(bHidden);
					++Count;
				}
			}
		}
		return Count;
	}

private:
	struct FBinding
	{
		uint64 Id = 0;
		FString Key;
		FVisibilityHandler Apply;
	};

	uint64 NextId = 1;
	TArray<FBinding> Bindings;
};

class FDogHiddenKeyScope
{
public:
	FDogHiddenKeyScope(const FDogHiddenKeyRegistry& InRegistry, const TArray<FString>& Keys)
		: Registry(InRegistry), HiddenKeys(Keys)
	{
		Registry.Apply(HiddenKeys, true);
	}

	~FDogHiddenKeyScope()
	{
		Restore();
	}

	FDogHiddenKeyScope(const FDogHiddenKeyScope&) = delete;
	FDogHiddenKeyScope& operator=(const FDogHiddenKeyScope&) = delete;

	void Restore()
	{
		if (bRestored)
		{
			return;
		}
		for (int32 Index = HiddenKeys.Num() - 1; Index >= 0; --Index)
		{
			TArray<FString> Key;
			Key.Add(HiddenKeys[Index]);
			Registry.Apply(Key, false);
		}
		bRestored = true;
	}

private:
	const FDogHiddenKeyRegistry& Registry;
	TArray<FString> HiddenKeys;
	bool bRestored = false;
};

struct FDogFrame
{
	int32 Width = 0;
	int32 Height = 0;
	TArray<FColor> Pixels;

	FDogRgbaImage ToRgba() const
	{
		FDogRgbaImage Out;
		Out.Width = Width;
		Out.Height = Height;
		Out.Pixels.SetNumUninitialized(static_cast<int32>(static_cast<int64>(Width) * static_cast<int64>(Height) * 4));
		for (int32 Index = 0; Index < Pixels.Num(); ++Index)
		{
			Out.Pixels[Index * 4] = Pixels[Index].R;
			Out.Pixels[Index * 4 + 1] = Pixels[Index].G;
			Out.Pixels[Index * 4 + 2] = Pixels[Index].B;
			Out.Pixels[Index * 4 + 3] = Pixels[Index].A;
		}
		return Out;
	}

	FDogFrame Crop(const FDogCropRect& Rect) const
	{
		check(Rect.FitsIn(Width, Height));
		check(Pixels.Num() == Width * Height);
		FDogFrame Out;
		Out.Width = Rect.Width;
		Out.Height = Rect.Height;
		Out.Pixels.SetNumUninitialized(Rect.Width * Rect.Height);
		for (int32 Row = 0; Row < Rect.Height; ++Row)
		{
			const int32 SrcOffset = (Rect.Y + Row) * Width + Rect.X;
			const int32 DstOffset = Row * Rect.Width;
			for (int32 Col = 0; Col < Rect.Width; ++Col)
			{
				Out.Pixels[DstOffset + Col] = Pixels[SrcOffset + Col];
			}
		}
		return Out;
	}
};

class FDogCapture
{
public:
	FDogCapture()
	{
		Handle = UGameViewportClient::OnScreenshotCaptured().AddRaw(this, &FDogCapture::Receive);
	}

	~FDogCapture()
	{
		UGameViewportClient::OnScreenshotCaptured().Remove(Handle);
	}

	FDogCapture(const FDogCapture&) = delete;
	FDogCapture& operator=(const FDogCapture&) = delete;

	FDogCaptureFence& GetFence()
	{
		return Fence;
	}

	const FDogCaptureFence& GetFence() const
	{
		return Fence;
	}

	const FDogFrameTelemetry& GetLastTelemetry() const
	{
		return LastTelemetry;
	}

	void Poll(int32 PendingAssets = 0, bool bStepWarmup = false)
	{
		DogPollCaptureFence(Fence, PendingAssets, bStepWarmup);
	}

	void Request()
	{
		ActiveRequest.Reset();
		Frame.Reset();
		FScreenshotRequest::RequestScreenshot(false);
	}

	void Request(const FDogCaptureRequest& InRequest)
	{
		check(!InRequest.bRequireSettled || Fence.IsSettled());
		ActiveRequest = InRequest;
		Frame.Reset();
		FScreenshotRequest::RequestScreenshot(false);
	}

	bool IsReady() const
	{
		return Frame.IsSet();
	}

	FDogFrame Take(int32 Tick = 0)
	{
		FDogFrame Out = MoveTemp(Frame.GetValue());
		Frame.Reset();
		if (ActiveRequest.IsSet() && ActiveRequest->bHasCrop)
		{
			Out = Out.Crop(ActiveRequest->Crop);
		}
		LastTelemetry = DogPollFrameTelemetry(Tick, Fence, 0, 1);
		LastTelemetry.VramBytes = static_cast<int64>(Out.Width) * static_cast<int64>(Out.Height) * 4;
		ActiveRequest.Reset();
		return Out;
	}

private:
	void Receive(int32 Width, int32 Height, const TArray<FColor>& Pixels)
	{
		Frame = FDogFrame{ Width, Height, Pixels };
	}

	FDelegateHandle Handle;
	TOptional<FDogFrame> Frame;
	TOptional<FDogCaptureRequest> ActiveRequest;
	FDogCaptureFence Fence;
	FDogFrameTelemetry LastTelemetry;
};

template <typename TSim>
class TDogPlayerBridge
{
public:
	using FAdapter = TDogGameBridgeAdapter<TSim>;
	using FTraits = TDogSimTraits<TSim>;
	using FState = typename FTraits::FState;
	using FCommand = typename FTraits::FCommand;
	using FData = typename FTraits::FData;

	explicit TDogPlayerBridge(
		FAdapter InAdapter,
		UWorld* InWorld = nullptr,
		int32 InCheckpointStride = TDogCheckpointLog<FState, FCommand>::DefaultStride)
		: Player(MakePlayer(InAdapter.Sim, InCheckpointStride))
		, World(InWorld)
	{
		InAdapter.Fence = &Player.GetCaptureFence();
		InAdapter.FrameAvailable = [this]() { return static_cast<bool>(FrameSource); };
		if (!InAdapter.RenderFrame)
		{
			InAdapter.RenderFrame = [this](
				const FDogCaptureRequest& Req,
				const std::string& OutDir,
				int32 Tick,
				const FState&,
				FDogCaptureFence& ActiveFence) -> FDogFrameOutput
			{
				return RenderUeFrame(Req, OutDir, Tick, ActiveFence);
			};
		}
		Session = std::make_unique<TDogBridgeSession<TSim>>(std::move(InAdapter));
	}

	~TDogPlayerBridge()
	{
		Stop();
	}

	TDogPlayerBridge(const TDogPlayerBridge&) = delete;
	TDogPlayerBridge& operator=(const TDogPlayerBridge&) = delete;

	TDogPlayer<TSim>& GetPlayer() { return Player; }
	const TDogPlayer<TSim>& GetPlayer() const { return Player; }
	FDogCaptureFence& GetCaptureFence() { return Player.GetCaptureFence(); }
	const FDogCaptureFence& GetCaptureFence() const { return Player.GetCaptureFence(); }
	FEngineShowFlags& GetShowFlags() { return ShowFlags; }
	const FEngineShowFlags& GetShowFlags() const { return ShowFlags; }
	const FDogFrameTelemetry& GetLastTelemetry() const { return LastTelemetry; }
	std::function<int32()> PendingAssetsProvider;
	std::function<bool(const FDogCaptureRequest&, EDogCaptureLayer, FDogFrame&)> FrameSource;
	FDogHiddenKeyRegistry HiddenKeys;

	void PollCapture(bool bStepWarmup = false)
	{
		std::lock_guard<std::mutex> Lock(Mutex);
		const int32 PendingAssets = PendingAssetsProvider ? PendingAssetsProvider() : 0;
		Player.PollCapture(PendingAssets, bStepWarmup);
	}

	std::string HandleLine(const std::string& Line, bool& bOutShouldClose)
	{
		std::lock_guard<std::mutex> Lock(Mutex);
		const int32 PendingAssets = PendingAssetsProvider ? PendingAssetsProvider() : 0;
		Player.PollCapture(PendingAssets, true);
		std::string Reply = Session->HandleLine(Line, bOutShouldClose);
		if (World && Session->IsLive())
		{
			DogMarkTick(World, Session->GetTick());
		}
		return Reply;
	}

	bool Start(uint16_t Port = 0)
	{
		if (Server) return true;
		Server = std::make_unique<FDogTcpServer>([this]() -> std::unique_ptr<IDogBridgeHandler>
		{
			return std::make_unique<FForwardedHandler>(*this);
		}, Port);
		if (!Server->Start())
		{
			Server.reset();
			return false;
		}
		return true;
	}

	void Stop()
	{
		if (Server)
		{
			Server->Stop();
			Server.reset();
		}
	}

	uint16_t GetPort() const
	{
		return Server ? Server->GetPort() : 0;
	}

private:
	static TDogPlayer<TSim> MakePlayer(const TSim& InSim, int32 InStride)
	{
		if constexpr (std::is_same_v<FData, FDogUnit>)
		{
			return TDogPlayer<TSim>(InSim, InStride);
		}
		else
		{
			return TDogPlayer<TSim>(FData{}, InSim, InStride);
		}
	}

	class FForwardedHandler final : public IDogBridgeHandler
	{
	public:
		explicit FForwardedHandler(TDogPlayerBridge& InOwner) : Owner(InOwner) {}
		std::string HandleLine(const std::string& Line, bool& bOutShouldClose) override
		{
			return Owner.HandleLine(Line, bOutShouldClose);
		}

	private:
		TDogPlayerBridge& Owner;
	};

	FDogFrameOutput RenderUeFrame(
		const FDogCaptureRequest& Req,
		const std::string& OutDir,
		int32 Tick,
		FDogCaptureFence& ActiveFence)
	{
		FDogUeTelemetryTimer Timer;
		Timer.Begin();

		auto MakeError = [&](const std::string& Kind, const std::string& Message) {
			FDogFrameOutput Out;
			Out.Telemetry = DogPollFrameTelemetry(Tick, ActiveFence, Timer.ElapsedNs(), 0);
			Out.ErrorKind = Kind;
			Out.ErrorMessage = Message;
			return Out;
		};

		if (!FrameSource)
		{
			return MakeError("unsupported", "UE frame capture requires TDogPlayerBridge::FrameSource to return real rendered pixels");
		}

		if (World && Req.WarmupFrames > 0)
		{
			DogCut(World);
			DogMarkTick(World, Tick);
		}

		const std::filesystem::path DirPath(OutDir);
		std::error_code DirError;
		std::filesystem::create_directories(DirPath, DirError);
		if (DirError)
		{
			return MakeError("crash", "cannot create frame output directory: " + DirError.message());
		}
		const std::filesystem::path ManifestPath = DirPath / "manifest.json";

		FDogHiddenKeyScope HiddenScope(HiddenKeys, Req.HiddenKeys);
		const FEngineShowFlags OriginalShowFlags = ShowFlags;
		FDogJsonValue LayerNames = FDogJsonValue::MakeArray();
		FDogJsonValue Files = FDogJsonValue::MakeObject();
		std::string ErrorKind;
		std::string ErrorMessage;
		int32 CompletedPasses = 0;

		for (EDogCaptureLayer Layer : Req.Layers)
		{
			const char* LayerName = DogCaptureLayerToWireName(Layer);
			DogApplyCaptureLayer(Layer, ShowFlags);
			FDogFrame Full;
			if (!FrameSource(Req, Layer, Full))
			{
				ErrorKind = "crash";
				ErrorMessage = std::string("frame source produced no pixels for layer ") + LayerName;
				break;
			}
			if (Full.Width != Req.Width || Full.Height != Req.Height ||
				static_cast<int64>(Full.Pixels.Num()) != static_cast<int64>(Full.Width) * static_cast<int64>(Full.Height))
			{
				ErrorKind = "crash";
				ErrorMessage = std::string("frame source dimensions or pixel count do not match capture request for layer ") + LayerName;
				break;
			}
			FDogFrame OutputFrame = Req.bHasCrop ? Full.Crop(Req.Crop) : Full;
			const std::filesystem::path PngPath = DirPath / (std::string(LayerName) + ".png");
			if (!DogWriteRgbaPng(PngPath.string(), OutputFrame.ToRgba()))
			{
				ErrorKind = "crash";
				ErrorMessage = std::string("cannot write PNG for layer ") + LayerName;
				break;
			}
			LayerNames.Add(FDogJsonValue::MakeString(LayerName));
			Files.Set(LayerName, FDogJsonValue::MakeString(PngPath.string()));
			++CompletedPasses;
		}

		ShowFlags = OriginalShowFlags;
		if (!ErrorKind.empty())
		{
			FDogFrameOutput Out = MakeError(ErrorKind, ErrorMessage);
			Out.Telemetry.SetPassCalls = CompletedPasses;
			return Out;
		}

		LastTelemetry = DogPollFrameTelemetry(Tick, ActiveFence, Timer.ElapsedNs(), CompletedPasses);
		FDogJsonValue TelJson = FDogJsonValue::MakeObject();
		TelJson.Set("tick", FDogJsonValue::MakeInt(LastTelemetry.Tick));
		TelJson.Set("draw_calls", FDogJsonValue::MakeInt(LastTelemetry.DrawCalls));
		TelJson.Set("set_pass_calls", FDogJsonValue::MakeInt(LastTelemetry.SetPassCalls));
		TelJson.Set("triangles", FDogJsonValue::MakeInt(LastTelemetry.Triangles));
		TelJson.Set("vram_bytes", FDogJsonValue::MakeInt(LastTelemetry.VramBytes));
		TelJson.Set("frame_time_ns", FDogJsonValue::MakeInt(LastTelemetry.FrameTimeNs));
		TelJson.Set("settled", FDogJsonValue::MakeBool(LastTelemetry.bSettled));

		FDogJsonValue HiddenJson = FDogJsonValue::MakeArray();
		for (const FString& Key : Req.HiddenKeys)
		{
			HiddenJson.Add(FDogJsonValue::MakeString(DogToStdString(Key)));
		}

		FDogJsonValue Manifest = FDogJsonValue::MakeObject();
		Manifest.Set("tick", FDogJsonValue::MakeInt(Tick));
		Manifest.Set("width", FDogJsonValue::MakeInt(Req.bHasCrop ? Req.Crop.Width : Req.Width));
		Manifest.Set("height", FDogJsonValue::MakeInt(Req.bHasCrop ? Req.Crop.Height : Req.Height));
		Manifest.Set("layers", std::move(LayerNames));
		Manifest.Set("files", std::move(Files));
		Manifest.Set("hidden_keys", std::move(HiddenJson));
		Manifest.Set("settled", FDogJsonValue::MakeBool(ActiveFence.IsSettled()));
		Manifest.Set("telemetry", std::move(TelJson));
		{
			std::ofstream File(ManifestPath, std::ios::binary | std::ios::trunc);
			if (!File)
			{
				return MakeError("crash", "cannot write frame manifest");
			}
			const std::string Payload = Manifest.ToJson();
			File.write(Payload.data(), static_cast<std::streamsize>(Payload.size()));
			if (!File.good())
			{
				return MakeError("crash", "cannot write frame manifest");
			}
		}
		FDogFrameOutput Out;
		Out.ManifestPath = ManifestPath.string();
		Out.Telemetry = LastTelemetry;
		return Out;
	}

	TDogPlayer<TSim> Player;
	UWorld* World = nullptr;
	FEngineShowFlags ShowFlags;
	FDogFrameTelemetry LastTelemetry{};
	std::unique_ptr<TDogBridgeSession<TSim>> Session;
	std::unique_ptr<FDogTcpServer> Server;
	std::mutex Mutex;
};
