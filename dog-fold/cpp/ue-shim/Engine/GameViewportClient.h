#pragma once

#include <functional>
#include <vector>
#include "CoreMinimal.h"

class FOnScreenshotCapturedDelegate
{
public:
	template <typename T>
	FDelegateHandle AddRaw(T* Instance, void (T::*Method)(int32, int32, const TArray<FColor>&))
	{
		const uint64 HandleId = ++NextId;
		Listeners.push_back(FListener{
			HandleId,
			[Instance, Method](int32 W, int32 H, const TArray<FColor>& P) { (Instance->*Method)(W, H, P); }
		});
		return FDelegateHandle{ HandleId };
	}

	void Remove(FDelegateHandle Handle)
	{
		for (size_t I = 0; I < Listeners.size(); ++I)
		{
			if (Listeners[I].Id == Handle.Id)
			{
				Listeners.erase(Listeners.begin() + static_cast<std::ptrdiff_t>(I));
				return;
			}
		}
	}

	void Broadcast(int32 Width, int32 Height, const TArray<FColor>& Pixels)
	{
		for (const FListener& L : Listeners)
		{
			L.Fn(Width, Height, Pixels);
		}
	}

private:
	struct FListener
	{
		uint64 Id = 0;
		std::function<void(int32, int32, const TArray<FColor>&)> Fn;
	};

	uint64 NextId = 0;
	std::vector<FListener> Listeners;
};

class UGameViewportClient
{
public:
	static FOnScreenshotCapturedDelegate& OnScreenshotCaptured()
	{
		static FOnScreenshotCapturedDelegate Delegate;
		return Delegate;
	}
};
