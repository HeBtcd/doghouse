#pragma once

#include <memory>
#include "CoreMinimal.h"
#include "Templates/SharedPointer.h"
#include "Engine/World.h"
#include "SceneView.h"

class FAutoRegister
{
};

class FWorldSceneViewExtension
{
public:
	FWorldSceneViewExtension(const FAutoRegister&, UWorld* InWorld)
		: World(InWorld)
	{
	}

	virtual ~FWorldSceneViewExtension() = default;
	virtual void SetupView(FSceneViewFamily& InViewFamily, FSceneView& InView) = 0;

	UWorld* GetWorld() const
	{
		return World;
	}

private:
	UWorld* World = nullptr;
};

namespace FSceneViewExtensions
{
	template <typename TExtension, typename... TArgs>
	TSharedRef<TExtension, ESPMode::ThreadSafe> NewExtension(TArgs&&... Args)
	{
		return TSharedRef<TExtension, ESPMode::ThreadSafe>(
			std::make_shared<TExtension>(FAutoRegister{}, std::forward<TArgs>(Args)...));
	}
}
