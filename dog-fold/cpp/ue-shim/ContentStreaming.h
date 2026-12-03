#pragma once

#include "CoreMinimal.h"

class ITextureStreamingManager
{
public:
	int32 GetNumWantingResources() const
	{
		return WantingResources;
	}

	void SetNumWantingResources(int32 Value)
	{
		WantingResources = Value;
	}

private:
	int32 WantingResources = 0;
};

class IStreamingManager
{
public:
	static IStreamingManager& Get()
	{
		static IStreamingManager Instance;
		return Instance;
	}

	ITextureStreamingManager& GetTextureStreamingManager()
	{
		return TextureStreamingManager;
	}

private:
	ITextureStreamingManager TextureStreamingManager;
};
