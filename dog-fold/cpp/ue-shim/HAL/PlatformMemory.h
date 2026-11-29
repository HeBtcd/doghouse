#pragma once

#include "CoreMinimal.h"

struct FPlatformMemoryStats
{
	uint64 UsedPhysical = 0;
};

struct FPlatformMemory
{
	inline static FPlatformMemoryStats ShimStats{};

	static FPlatformMemoryStats GetStats()
	{
		return ShimStats;
	}
};
