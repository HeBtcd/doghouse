#pragma once

#include "CoreMinimal.h"

class FShaderPipelineCache
{
public:
	inline static uint32 RemainingPrecompiles = 0;

	static uint32 NumPrecompilesRemaining()
	{
		return RemainingPrecompiles;
	}
};
