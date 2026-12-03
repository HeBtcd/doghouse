#pragma once

#include <cstring>
#include <fstream>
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

inline void DogPngAppendU32(TArray<uint8>& Out, uint32 Value)
{
	Out.Add(static_cast<uint8>((Value >> 24) & 0xffu));
	Out.Add(static_cast<uint8>((Value >> 16) & 0xffu));
	Out.Add(static_cast<uint8>((Value >> 8) & 0xffu));
	Out.Add(static_cast<uint8>(Value & 0xffu));
}

inline uint32 DogCrc32Update(uint32 Crc, const uint8* Data, size_t Count)
{
	for (size_t Index = 0; Index < Count; ++Index)
	{
		Crc ^= Data[Index];
		for (int32 Bit = 0; Bit < 8; ++Bit)
		{
			Crc = (Crc & 1u) != 0u ? (Crc >> 1) ^ 0xedb88320u : (Crc >> 1);
		}
	}
	return Crc;
}

inline uint32 DogCrc32(const char Type[4], TConstArrayView<uint8> Data)
{
	uint32 Crc = 0xffffffffu;
	Crc = DogCrc32Update(Crc, reinterpret_cast<const uint8*>(Type), 4);
	if (Data.Num() > 0)
	{
		Crc = DogCrc32Update(Crc, Data.GetData(), static_cast<size_t>(Data.Num()));
	}
	return Crc ^ 0xffffffffu;
}

inline void DogPngAppendChunk(TArray<uint8>& Out, const char Type[4], TConstArrayView<uint8> Data)
{
	DogPngAppendU32(Out, static_cast<uint32>(Data.Num()));
	for (int32 Index = 0; Index < 4; ++Index)
	{
		Out.Add(static_cast<uint8>(Type[Index]));
	}
	for (int32 Index = 0; Index < Data.Num(); ++Index)
	{
		Out.Add(Data[Index]);
	}
	DogPngAppendU32(Out, DogCrc32(Type, Data));
}

inline uint32 DogAdler32(TConstArrayView<uint8> Data)
{
	uint32 A = 1;
	uint32 B = 0;
	for (int32 Index = 0; Index < Data.Num(); ++Index)
	{
		A = (A + Data[Index]) % 65521u;
		B = (B + A) % 65521u;
	}
	return (B << 16) | A;
}

inline bool DogEncodeRgbaPng(const FDogRgbaImage& Image, TArray<uint8>& OutPng)
{
	if (Image.Width <= 0 || Image.Height <= 0 ||
		static_cast<int64>(Image.Pixels.Num()) != static_cast<int64>(Image.Width) * static_cast<int64>(Image.Height) * 4)
	{
		return false;
	}

	const int64 RowBytes64 = static_cast<int64>(Image.Width) * 4 + 1;
	const int64 RawBytes64 = RowBytes64 * static_cast<int64>(Image.Height);
	if (RawBytes64 > 0x7fffffffll)
	{
		return false;
	}
	const int32 RowBytes = static_cast<int32>(RowBytes64);
	const int32 RawBytes = static_cast<int32>(RawBytes64);
	TArray<uint8> Raw;
	Raw.SetNumUninitialized(RawBytes);
	for (int32 Row = 0; Row < Image.Height; ++Row)
	{
		const int32 RawOffset = Row * RowBytes;
		Raw[RawOffset] = 0;
		std::memcpy(
			Raw.GetData() + RawOffset + 1,
			Image.Pixels.GetData() + static_cast<int64>(Row) * static_cast<int64>(Image.Width) * 4,
			static_cast<size_t>(Image.Width) * 4);
	}

	TArray<uint8> Zlib;
	Zlib.Add(0x78);
	Zlib.Add(0x01);
	int32 Offset = 0;
	while (Offset < RawBytes)
	{
		const int32 Remaining = RawBytes - Offset;
		const int32 BlockBytes = FMath::Min(Remaining, 65535);
		const bool bFinal = Offset + BlockBytes >= RawBytes;
		Zlib.Add(bFinal ? 1 : 0);
		Zlib.Add(static_cast<uint8>(BlockBytes & 0xff));
		Zlib.Add(static_cast<uint8>((BlockBytes >> 8) & 0xff));
		const int32 NotBytes = ~BlockBytes & 0xffff;
		Zlib.Add(static_cast<uint8>(NotBytes & 0xff));
		Zlib.Add(static_cast<uint8>((NotBytes >> 8) & 0xff));
		for (int32 Index = 0; Index < BlockBytes; ++Index)
		{
			Zlib.Add(Raw[Offset + Index]);
		}
		Offset += BlockBytes;
	}
	DogPngAppendU32(Zlib, DogAdler32(TConstArrayView<uint8>(Raw)));

	static const uint8 Signature[] = { 137, 80, 78, 71, 13, 10, 26, 10 };
	for (uint8 Byte : Signature)
	{
		OutPng.Add(Byte);
	}
	TArray<uint8> Header;
	DogPngAppendU32(Header, static_cast<uint32>(Image.Width));
	DogPngAppendU32(Header, static_cast<uint32>(Image.Height));
	Header.Add(8);
	Header.Add(6);
	Header.Add(0);
	Header.Add(0);
	Header.Add(0);
	DogPngAppendChunk(OutPng, "IHDR", TConstArrayView<uint8>(Header));
	DogPngAppendChunk(OutPng, "IDAT", TConstArrayView<uint8>(Zlib));
	DogPngAppendChunk(OutPng, "IEND", TConstArrayView<uint8>());
	return true;
}

inline bool DogWriteRgbaPng(const std::string& Path, const FDogRgbaImage& Image)
{
	TArray<uint8> Encoded;
	if (!DogEncodeRgbaPng(Image, Encoded))
	{
		return false;
	}
	std::ofstream File(Path, std::ios::binary | std::ios::trunc);
	if (!File)
	{
		return false;
	}
	File.write(reinterpret_cast<const char*>(Encoded.GetData()), static_cast<std::streamsize>(Encoded.Num()));
	return File.good();
}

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
