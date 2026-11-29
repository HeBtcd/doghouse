#pragma once

#include <chrono>
#include "CoreMinimal.h"

struct FPlatformTime
{
	static uint64 Cycles64()
	{
		const auto Now = std::chrono::steady_clock::now().time_since_epoch();
		return static_cast<uint64>(std::chrono::duration_cast<std::chrono::nanoseconds>(Now).count());
	}

	static double ToSeconds64(uint64 Cycles)
	{
		return static_cast<double>(Cycles) / 1000000000.0;
	}
};
