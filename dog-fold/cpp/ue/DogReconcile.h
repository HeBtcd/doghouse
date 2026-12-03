#pragma once

#include "CoreMinimal.h"

enum class EDogSlotState : uint8
{
	Loading,
	Ready,
	Releasing
};

template <typename TKey, typename TAsset>
struct TDogDesiredAsset
{
	TKey Key{};
	TAsset Asset{};

	bool operator==(const TDogDesiredAsset&) const = default;
};

template <typename TKey, typename TAsset, typename THandle, typename TInstance>
struct TDogReconcileSlot
{
	TKey Key{};
	TAsset Asset{};
	EDogSlotState State = EDogSlotState::Loading;
	THandle Handle{};
	TInstance Instance{};
};

template <typename TKey, typename TAsset, typename THandle, typename TInstance>
class TDogReconciler
{
public:
	using FDesired = TDogDesiredAsset<TKey, TAsset>;
	using FSlot = TDogReconcileSlot<TKey, TAsset, THandle, TInstance>;
	using FStartLoadFn = TFunction<THandle(const TKey&, const TAsset&)>;
	using FCancelLoadFn = TFunction<void(const THandle&)>;
	using FReturnToPoolFn = TFunction<void(const TAsset&, const TInstance&)>;
	using FTryAcquirePoolFn = TFunction<bool(const TAsset&, TInstance&)>;

	TDogReconciler(
		FStartLoadFn InStartLoad,
		FCancelLoadFn InCancelLoad,
		FReturnToPoolFn InReturnToPool,
		FTryAcquirePoolFn InTryAcquireFromPool = nullptr,
		bool bInDeferRelease = false)
		: StartLoad(MoveTemp(InStartLoad))
		, CancelLoad(MoveTemp(InCancelLoad))
		, ReturnToPool(MoveTemp(InReturnToPool))
		, TryAcquireFromPool(MoveTemp(InTryAcquireFromPool))
		, bDeferRelease(bInDeferRelease)
	{
		check(StartLoad && CancelLoad && ReturnToPool);
	}

	int32 GetPendingLoads() const
	{
		return PendingLoads;
	}

	int32 GetReadyCount() const
	{
		return ReadyCount;
	}

	int32 GetReleasingCount() const
	{
		return ReleasingCount;
	}

	bool IsCaptureReady() const
	{
		return PendingLoads == 0;
	}

	const TMap<TKey, FSlot>& GetSlots() const
	{
		return Slots;
	}

	const FSlot* FindSlot(const TKey& Key) const
	{
		return Slots.Find(Key);
	}

	void Reconcile(TConstArrayView<FDesired> Desired)
	{
		TMap<TKey, TAsset> DesiredMap;
		TArray<TKey> DesiredKeys;
		DesiredKeys.Reserve(Desired.Num());
		for (const FDesired& Item : Desired)
		{
			check(!DesiredMap.Contains(Item.Key));
			DesiredMap.Add(Item.Key, Item.Asset);
			DesiredKeys.Add(Item.Key);
		}
		DesiredKeys.Sort();

		TArray<TKey> ActiveKeys;
		Slots.GetKeys(ActiveKeys);
		ActiveKeys.Sort();

		for (const TKey& Key : ActiveKeys)
		{
			FSlot* SlotPtr = Slots.Find(Key);
			if (!SlotPtr)
			{
				continue;
			}
			const TAsset* DesiredAssetPtr = DesiredMap.Find(Key);
			const bool bStillDesired = DesiredAssetPtr != nullptr;
			const bool bSameAsset = bStillDesired && SlotPtr->Asset == *DesiredAssetPtr;

			if (bSameAsset)
			{
				if (SlotPtr->State == EDogSlotState::Releasing)
				{
					SlotPtr->State = EDogSlotState::Ready;
					--ReleasingCount;
					++ReadyCount;
				}
				continue;
			}

			switch (SlotPtr->State)
			{
			case EDogSlotState::Loading:
			{
				const THandle OldHandle = SlotPtr->Handle;
				const TAsset OldAsset = SlotPtr->Asset;
				LoadingHandleToKey.Remove(OldHandle);
				CancelledHandles.Add(OldHandle, OldAsset);
				Slots.Remove(Key);
				--PendingLoads;
				CancelLoad(OldHandle);
				break;
			}
			case EDogSlotState::Ready:
			{
				--ReadyCount;
				SlotPtr->State = EDogSlotState::Releasing;
				SlotPtr->Handle = THandle{};
				++ReleasingCount;
				if (!bDeferRelease || bStillDesired)
				{
					CompleteRelease(Key);
				}
				break;
			}
			case EDogSlotState::Releasing:
			{
				if (!bDeferRelease || bStillDesired)
				{
					CompleteRelease(Key);
				}
				break;
			}
			}
		}

		for (const TKey& Key : DesiredKeys)
		{
			if (Slots.Contains(Key))
			{
				continue;
			}
			const TAsset& Asset = DesiredMap[Key];
			TInstance PooledInstance{};
			if (TryAcquireFromPool && TryAcquireFromPool(Asset, PooledInstance))
			{
				FSlot NewSlot;
				NewSlot.Key = Key;
				NewSlot.Asset = Asset;
				NewSlot.State = EDogSlotState::Ready;
				NewSlot.Instance = MoveTemp(PooledInstance);
				Slots.Add(Key, MoveTemp(NewSlot));
				++ReadyCount;
			}
			else
			{
				bSyncCompleted = false;
				bSyncFailed = false;
				bInStartLoad = true;
				const THandle Handle = StartLoad(Key, Asset);
				bInStartLoad = false;

				if (bSyncCompleted && Handle == SyncHandle)
				{
					FSlot NewSlot;
					NewSlot.Key = Key;
					NewSlot.Asset = Asset;
					NewSlot.State = EDogSlotState::Ready;
					NewSlot.Instance = MoveTemp(SyncInstance);
					Slots.Add(Key, MoveTemp(NewSlot));
					++ReadyCount;
					SyncInstance = TInstance{};
					SyncHandle = THandle{};
				}
				else if (bSyncFailed && Handle == SyncHandle)
				{
					SyncHandle = THandle{};
				}
				else
				{
					SyncInstance = TInstance{};
					SyncHandle = THandle{};
					FSlot NewSlot;
					NewSlot.Key = Key;
					NewSlot.Asset = Asset;
					NewSlot.State = EDogSlotState::Loading;
					NewSlot.Handle = Handle;
					Slots.Add(Key, MoveTemp(NewSlot));
					LoadingHandleToKey.Add(Handle, Key);
					++PendingLoads;
				}
			}
		}
	}

	bool CompleteLoad(const THandle& Handle, const TInstance& Instance)
	{
		if (const TKey* KeyPtr = LoadingHandleToKey.Find(Handle))
		{
			const TKey Key = *KeyPtr;
			LoadingHandleToKey.Remove(Handle);
			FSlot& Slot = Slots[Key];
			Slot.State = EDogSlotState::Ready;
			Slot.Handle = THandle{};
			Slot.Instance = Instance;
			--PendingLoads;
			++ReadyCount;
			return true;
		}
		if (bInStartLoad && !bSyncCompleted && !bSyncFailed)
		{
			bSyncCompleted = true;
			SyncHandle = Handle;
			SyncInstance = Instance;
			return true;
		}
		if (const TAsset* CancelledAssetPtr = CancelledHandles.Find(Handle))
		{
			const TAsset Asset = *CancelledAssetPtr;
			CancelledHandles.Remove(Handle);
			ReturnToPool(Asset, Instance);
		}
		return false;
	}

	bool FailLoad(const THandle& Handle)
	{
		if (const TKey* KeyPtr = LoadingHandleToKey.Find(Handle))
		{
			const TKey Key = *KeyPtr;
			LoadingHandleToKey.Remove(Handle);
			Slots.Remove(Key);
			--PendingLoads;
			return true;
		}
		if (bInStartLoad && !bSyncCompleted && !bSyncFailed)
		{
			bSyncFailed = true;
			SyncHandle = Handle;
			return true;
		}
		return CancelledHandles.Remove(Handle) > 0;
	}

	bool CompleteRelease(const TKey& Key)
	{
		FSlot* SlotPtr = Slots.Find(Key);
		if (!SlotPtr || SlotPtr->State != EDogSlotState::Releasing)
		{
			return false;
		}
		const TAsset Asset = SlotPtr->Asset;
		const TInstance Instance = SlotPtr->Instance;
		Slots.Remove(Key);
		--ReleasingCount;
		ReturnToPool(Asset, Instance);
		return true;
	}

	int32 FlushReleases()
	{
		TArray<TKey> AllKeys;
		Slots.GetKeys(AllKeys);
		TArray<TKey> ToRelease;
		for (const TKey& Key : AllKeys)
		{
			if (const FSlot* Slot = Slots.Find(Key); Slot && Slot->State == EDogSlotState::Releasing)
			{
				ToRelease.Add(Key);
			}
		}
		ToRelease.Sort();
		for (const TKey& Key : ToRelease)
		{
			CompleteRelease(Key);
		}
		return ToRelease.Num();
	}

	void Clear()
	{
		Reconcile(TConstArrayView<FDesired>());
		FlushReleases();
		CancelledHandles.Empty();
	}

private:
	FStartLoadFn StartLoad;
	FCancelLoadFn CancelLoad;
	FReturnToPoolFn ReturnToPool;
	FTryAcquirePoolFn TryAcquireFromPool;
	bool bDeferRelease = false;

	TMap<TKey, FSlot> Slots;
	TMap<THandle, TKey> LoadingHandleToKey;
	TMap<THandle, TAsset> CancelledHandles;

	int32 PendingLoads = 0;
	int32 ReadyCount = 0;
	int32 ReleasingCount = 0;

	bool bInStartLoad = false;
	bool bSyncCompleted = false;
	bool bSyncFailed = false;
	THandle SyncHandle{};
	TInstance SyncInstance{};
};
