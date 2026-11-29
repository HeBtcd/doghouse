#pragma once

#include "CoreMinimal.h"

class APlayerCameraManager
{
public:
	void SetGameCameraCutThisFrame()
	{
		++CameraCutCount;
	}

	int32 CameraCutCount = 0;
};
