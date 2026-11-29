#pragma once

#include <cstring>
#include <string>
#include "CoreMinimal.h"
#include "DogReconcile.h"

enum class EDogCaptureLayer : uint8
{
	Color = 0,
	Ui = 1,
	Gameplay = 2,
	Albedo = 3,
	Normal = 4,
	Roughness = 5,
	Depth = 6,
	Linear = 7,
	Overdraw = 8,
	Collider = 9,
	Id = 10,
	Emission = 11
};

inline const char* DogCaptureLayerToWireName(EDogCaptureLayer Layer)
{
	switch (Layer)
	{
	case EDogCaptureLayer::Color: return "color";
	case EDogCaptureLayer::Ui: return "ui";
	case EDogCaptureLayer::Gameplay: return "gameplay";
	case EDogCaptureLayer::Albedo: return "albedo";
	case EDogCaptureLayer::Normal: return "normal";
	case EDogCaptureLayer::Roughness: return "roughness";
	case EDogCaptureLayer::Depth: return "depth";
	case EDogCaptureLayer::Linear: return "linear";
	case EDogCaptureLayer::Overdraw: return "overdraw";
	case EDogCaptureLayer::Collider: return "collider";
	case EDogCaptureLayer::Id: return "id";
	case EDogCaptureLayer::Emission: return "emission";
	default: return "color";
	}
}

inline bool DogTryParseCaptureLayer(const std::string& Value, EDogCaptureLayer& OutLayer)
{
	if (Value == "color") { OutLayer = EDogCaptureLayer::Color; return true; }
	if (Value == "ui") { OutLayer = EDogCaptureLayer::Ui; return true; }
	if (Value == "gameplay") { OutLayer = EDogCaptureLayer::Gameplay; return true; }
	if (Value == "albedo") { OutLayer = EDogCaptureLayer::Albedo; return true; }
	if (Value == "normal") { OutLayer = EDogCaptureLayer::Normal; return true; }
	if (Value == "roughness") { OutLayer = EDogCaptureLayer::Roughness; return true; }
	if (Value == "depth") { OutLayer = EDogCaptureLayer::Depth; return true; }
	if (Value == "linear") { OutLayer = EDogCaptureLayer::Linear; return true; }
	if (Value == "overdraw") { OutLayer = EDogCaptureLayer::Overdraw; return true; }
	if (Value == "collider") { OutLayer = EDogCaptureLayer::Collider; return true; }
	if (Value == "id") { OutLayer = EDogCaptureLayer::Id; return true; }
	if (Value == "emission") { OutLayer = EDogCaptureLayer::Emission; return true; }
	return false;
}

enum class EDogCaptureBlockers : uint32
{
	None = 0,
	PendingAssets = 1u << 0,
	PendingMips = 1u << 1,
	PendingShaders = 1u << 2,
	TemporalWarmup = 1u << 3
};

inline constexpr EDogCaptureBlockers operator|(EDogCaptureBlockers A, EDogCaptureBlockers B)
{
	return static_cast<EDogCaptureBlockers>(static_cast<uint32>(A) | static_cast<uint32>(B));
}

inline constexpr EDogCaptureBlockers operator&(EDogCaptureBlockers A, EDogCaptureBlockers B)
{
	return static_cast<EDogCaptureBlockers>(static_cast<uint32>(A) & static_cast<uint32>(B));
}

inline EDogCaptureBlockers& operator|=(EDogCaptureBlockers& A, EDogCaptureBlockers B)
{
	A = A | B;
	return A;
}

inline constexpr bool DogHasBlockerFlag(EDogCaptureBlockers Mask, EDogCaptureBlockers Flag)
{
	return (static_cast<uint32>(Mask) & static_cast<uint32>(Flag)) != 0u;
}

struct FDogCaptureReadiness
{
	int32 PendingAssets = 0;
	int32 PendingMips = 0;
	int32 PendingShaders = 0;
	int32 TemporalWarmupRemaining = 0;
	EDogCaptureBlockers BlockingFlags = EDogCaptureBlockers::None;
	bool bIsSettled = true;

	bool operator==(const FDogCaptureReadiness&) const = default;
};

class FDogCaptureFence
{
public:
	int32 GetPendingAssets() const { return PendingAssets; }
	int32 GetPendingMips() const { return PendingMips; }
	int32 GetPendingShaders() const { return PendingShaders; }
	int32 GetTemporalWarmupRemaining() const { return TemporalWarmupRemaining; }

	void SetPendingAssets(int32 Value)
	{
		check(Value >= 0);
		PendingAssets = Value;
	}

	void SetPendingMips(int32 Value)
	{
		check(Value >= 0);
		PendingMips = Value;
	}

	void SetPendingShaders(int32 Value)
	{
		check(Value >= 0);
		PendingShaders = Value;
	}

	void SetTemporalWarmupRemaining(int32 Value)
	{
		check(Value >= 0);
		TemporalWarmupRemaining = Value;
	}

	void UpdatePending(int32 Assets, int32 Mips, int32 Shaders)
	{
		SetPendingAssets(Assets);
		SetPendingMips(Mips);
		SetPendingShaders(Shaders);
	}

	template <typename TKey, typename TAsset, typename THandle, typename TInstance>
	void SyncFromReconciler(const TDogReconciler<TKey, TAsset, THandle, TInstance>& Reconciler)
	{
		SetPendingAssets(Reconciler.GetPendingLoads());
	}

	void BeginWarmup(int32 Frames)
	{
		SetTemporalWarmupRemaining(Frames);
	}

	void StepWarmup(int32 Frames = 1)
	{
		check(Frames >= 0);
		TemporalWarmupRemaining = TemporalWarmupRemaining > Frames ? (TemporalWarmupRemaining - Frames) : 0;
	}

	FDogCaptureReadiness GetReadiness() const
	{
		EDogCaptureBlockers Flags = EDogCaptureBlockers::None;
		if (PendingAssets > 0) Flags |= EDogCaptureBlockers::PendingAssets;
		if (PendingMips > 0) Flags |= EDogCaptureBlockers::PendingMips;
		if (PendingShaders > 0) Flags |= EDogCaptureBlockers::PendingShaders;
		if (TemporalWarmupRemaining > 0) Flags |= EDogCaptureBlockers::TemporalWarmup;
		return FDogCaptureReadiness{
			PendingAssets,
			PendingMips,
			PendingShaders,
			TemporalWarmupRemaining,
			Flags,
			Flags == EDogCaptureBlockers::None
		};
	}

	bool IsSettled() const
	{
		return PendingAssets == 0 && PendingMips == 0 && PendingShaders == 0 && TemporalWarmupRemaining == 0;
	}

	void Reset()
	{
		PendingAssets = 0;
		PendingMips = 0;
		PendingShaders = 0;
		TemporalWarmupRemaining = 0;
	}

private:
	int32 PendingAssets = 0;
	int32 PendingMips = 0;
	int32 PendingShaders = 0;
	int32 TemporalWarmupRemaining = 0;
};

struct FDogRgbaImage
{
	int32 Width = 0;
	int32 Height = 0;
	TArray<uint8> Pixels;
};

struct FDogCropRect
{
	int32 X = 0;
	int32 Y = 0;
	int32 Width = 0;
	int32 Height = 0;

	bool operator==(const FDogCropRect&) const = default;

	bool IsValid() const
	{
		return X >= 0 && Y >= 0 && Width > 0 && Height > 0;
	}

	bool FitsIn(int32 ImageWidth, int32 ImageHeight) const
	{
		return IsValid() &&
			ImageWidth > 0 &&
			ImageHeight > 0 &&
			static_cast<int64>(X) + static_cast<int64>(Width) <= static_cast<int64>(ImageWidth) &&
			static_cast<int64>(Y) + static_cast<int64>(Height) <= static_cast<int64>(ImageHeight);
	}

	TArray<uint8> CropRgba(TConstArrayView<uint8> SourceRgba, int32 ImageWidth, int32 ImageHeight) const
	{
		if (!FitsIn(ImageWidth, ImageHeight) ||
			static_cast<int64>(SourceRgba.Num()) != static_cast<int64>(ImageWidth) * static_cast<int64>(ImageHeight) * 4)
		{
			check(false);
			return TArray<uint8>();
		}
		const int32 OutBytes = Width * Height * 4;
		TArray<uint8> Out;
		Out.SetNumUninitialized(OutBytes);
		const int32 RowBytes = Width * 4;
		const int32 SrcStride = ImageWidth * 4;
		for (int32 Row = 0; Row < Height; ++Row)
		{
			const int32 SrcOffset = (Y + Row) * SrcStride + X * 4;
			const int32 DstOffset = Row * RowBytes;
			std::memcpy(Out.GetData() + DstOffset, SourceRgba.GetData() + SrcOffset, static_cast<size_t>(RowBytes));
		}
		return Out;
	}

	FDogRgbaImage Crop(const FDogRgbaImage& Image) const
	{
		FDogRgbaImage Out;
		Out.Width = Width;
		Out.Height = Height;
		Out.Pixels = CropRgba(TConstArrayView<uint8>(Image.Pixels), Image.Width, Image.Height);
		return Out;
	}
};

struct FDogCaptureRequest
{
	TArray<EDogCaptureLayer> Layers{ EDogCaptureLayer::Color };
	int32 Width = 640;
	int32 Height = 360;
	int32 WarmupFrames = 0;
	TArray<FString> HiddenKeys;
	bool bHasCrop = false;
	FDogCropRect Crop{};
	bool bRequireSettled = false;

	void SetCrop(const FDogCropRect& InCrop)
	{
		check(InCrop.FitsIn(Width, Height));
		bHasCrop = true;
		Crop = InCrop;
	}

	void ClearCrop()
	{
		bHasCrop = false;
		Crop = FDogCropRect{};
	}
};

struct FDogFrameTelemetry
{
	int32 Tick = 0;
	int32 DrawCalls = 0;
	int32 SetPassCalls = 0;
	int64 Triangles = 0;
	int64 VramBytes = 0;
	int64 FrameTimeNs = 0;
	bool bSettled = false;

	bool operator==(const FDogFrameTelemetry&) const = default;
};
