#pragma once

#include <functional>
#include <vector>
#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"

class FConstPlayerControllerIterator
{
public:
	struct FEntry
	{
		APlayerController* Ptr = nullptr;
		APlayerController* Get() const { return Ptr; }
	};

	explicit FConstPlayerControllerIterator(const std::vector<APlayerController*>& InControllers)
		: Controllers(InControllers)
	{
		SyncEntry();
	}

	explicit operator bool() const
	{
		return Index < Controllers.size();
	}

	FConstPlayerControllerIterator& operator++()
	{
		++Index;
		SyncEntry();
		return *this;
	}

	const FEntry* operator->() const
	{
		return &Current;
	}

private:
	void SyncEntry()
	{
		Current.Ptr = Index < Controllers.size() ? Controllers[Index] : nullptr;
	}

	const std::vector<APlayerController*>& Controllers;
	size_t Index = 0;
	FEntry Current{};
};

class UWorld
{
public:
	std::vector<APlayerController*> Controllers;

	FConstPlayerControllerIterator GetPlayerControllerIterator() const
	{
		return FConstPlayerControllerIterator(Controllers);
	}
};

class FWorldCleanupDelegate
{
public:
	template <typename FFn>
	void AddLambda(FFn&& Fn)
	{
		Callbacks.emplace_back(std::forward<FFn>(Fn));
	}

	void Broadcast(UWorld* World, bool bSessionEnded, bool bCleanupResources)
	{
		for (const auto& Cb : Callbacks)
		{
			Cb(World, bSessionEnded, bCleanupResources);
		}
	}

private:
	std::vector<std::function<void(UWorld*, bool, bool)>> Callbacks;
};

struct FWorldDelegates
{
	inline static FWorldCleanupDelegate OnWorldCleanup{};
};
