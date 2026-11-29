#nullable enable
using System;
using System.Collections.Generic;

namespace Dog.Sim
{
    public enum SlotState
    {
        Loading,
        Ready,
        Releasing
    }

    public readonly struct DesiredAsset<TKey, TAsset> : IEquatable<DesiredAsset<TKey, TAsset>>
        where TKey : notnull
        where TAsset : notnull
    {
        public DesiredAsset(TKey key, TAsset asset)
        {
            if (key is null) throw new ArgumentNullException(nameof(key));
            if (asset is null) throw new ArgumentNullException(nameof(asset));
            Key = key;
            Asset = asset;
        }

        public TKey Key { get; }
        public TAsset Asset { get; }

        public bool Equals(DesiredAsset<TKey, TAsset> other) =>
            EqualityComparer<TKey>.Default.Equals(Key, other.Key) &&
            EqualityComparer<TAsset>.Default.Equals(Asset, other.Asset);

        public override bool Equals(object? obj) => obj is DesiredAsset<TKey, TAsset> other && Equals(other);
        public override int GetHashCode() => HashCode.Combine(Key, Asset);
    }

    public readonly struct ReconcileSlot<TKey, TAsset, THandle, TInstance>
        where TKey : notnull
        where TAsset : notnull
    {
        internal ReconcileSlot(TKey key, TAsset asset, SlotState state, THandle handle, TInstance instance)
        {
            Key = key;
            Asset = asset;
            State = state;
            Handle = handle;
            Instance = instance;
        }

        public TKey Key { get; }
        public TAsset Asset { get; }
        public SlotState State { get; }
        public THandle Handle { get; }
        public TInstance Instance { get; }
    }

    public delegate bool TryAcquirePooled<TAsset, TInstance>(TAsset asset, out TInstance instance);

    public sealed class Reconciler<TKey, TAsset, THandle, TInstance>
        where TKey : notnull
        where TAsset : notnull
        where THandle : notnull
    {
        private readonly Func<TKey, TAsset, THandle> startLoad;
        private readonly Action<THandle> cancelLoad;
        private readonly Action<TAsset, TInstance> returnToPool;
        private readonly TryAcquirePooled<TAsset, TInstance>? tryAcquireFromPool;
        private readonly bool deferRelease;
        private readonly IEqualityComparer<TAsset> assetComparer;

        private readonly SortedDictionary<TKey, ReconcileSlot<TKey, TAsset, THandle, TInstance>> slots;
        private readonly Dictionary<THandle, TKey> loadingHandleToKey = new Dictionary<THandle, TKey>();
        private readonly Dictionary<THandle, TAsset> cancelledHandles = new Dictionary<THandle, TAsset>();

        private readonly SortedDictionary<TKey, TAsset> desiredScratch;
        private readonly List<TKey> keysScratch = new List<TKey>();

        private int pendingLoads;
        private int readyCount;
        private int releasingCount;

        private bool inStartLoad;
        private bool syncCompleted;
        private bool syncFailed;
        private THandle syncHandle = default!;
        private TInstance syncInstance = default!;

        public Reconciler(
            Func<TKey, TAsset, THandle> startLoad,
            Action<THandle> cancelLoad,
            Action<TAsset, TInstance> returnToPool,
            TryAcquirePooled<TAsset, TInstance>? tryAcquireFromPool = null,
            bool deferRelease = false,
            IComparer<TKey>? keyComparer = null,
            IEqualityComparer<TAsset>? assetComparer = null)
        {
            this.startLoad = startLoad ?? throw new ArgumentNullException(nameof(startLoad));
            this.cancelLoad = cancelLoad ?? throw new ArgumentNullException(nameof(cancelLoad));
            this.returnToPool = returnToPool ?? throw new ArgumentNullException(nameof(returnToPool));
            this.tryAcquireFromPool = tryAcquireFromPool;
            this.deferRelease = deferRelease;
            var comparer = keyComparer ?? Comparer<TKey>.Default;
            this.assetComparer = assetComparer ?? EqualityComparer<TAsset>.Default;
            slots = new SortedDictionary<TKey, ReconcileSlot<TKey, TAsset, THandle, TInstance>>(comparer);
            desiredScratch = new SortedDictionary<TKey, TAsset>(comparer);
        }

        public int PendingLoads => pendingLoads;
        public int ReadyCount => readyCount;
        public int ReleasingCount => releasingCount;
        public bool IsCaptureReady => pendingLoads == 0;
        public IReadOnlyDictionary<TKey, ReconcileSlot<TKey, TAsset, THandle, TInstance>> Slots => slots;

        public bool TryGetSlot(TKey key, out ReconcileSlot<TKey, TAsset, THandle, TInstance> slot)
        {
            if (key is null) throw new ArgumentNullException(nameof(key));
            return slots.TryGetValue(key, out slot);
        }

        public void Reconcile(IEnumerable<DesiredAsset<TKey, TAsset>> desired)
        {
            if (desired == null) throw new ArgumentNullException(nameof(desired));
            desiredScratch.Clear();
            foreach (var item in desired) AddDesiredChecked(item);
            ApplyDiff();
        }

        public void ReconcileSpan(ReadOnlySpan<DesiredAsset<TKey, TAsset>> desired)
        {
            desiredScratch.Clear();
            for (var i = 0; i < desired.Length; i++) AddDesiredChecked(desired[i]);
            ApplyDiff();
        }

        public bool CompleteLoad(THandle handle, TInstance instance)
        {
            if (handle is null) throw new ArgumentNullException(nameof(handle));
            if (loadingHandleToKey.Remove(handle, out var key))
            {
                var existing = slots[key];
                slots[key] = new ReconcileSlot<TKey, TAsset, THandle, TInstance>(key, existing.Asset, SlotState.Ready, default!, instance);
                pendingLoads--;
                readyCount++;
                return true;
            }

            if (inStartLoad && !syncCompleted && !syncFailed)
            {
                syncCompleted = true;
                syncHandle = handle;
                syncInstance = instance;
                return true;
            }

            if (cancelledHandles.Remove(handle, out var cancelledAsset))
            {
                returnToPool(cancelledAsset, instance);
            }
            return false;
        }

        public bool FailLoad(THandle handle)
        {
            if (handle is null) throw new ArgumentNullException(nameof(handle));
            if (loadingHandleToKey.Remove(handle, out var key))
            {
                slots.Remove(key);
                pendingLoads--;
                return true;
            }
            if (inStartLoad && !syncCompleted && !syncFailed)
            {
                syncFailed = true;
                syncHandle = handle;
                return true;
            }
            return cancelledHandles.Remove(handle);
        }

        public bool CompleteRelease(TKey key)
        {
            if (key is null) throw new ArgumentNullException(nameof(key));
            if (!slots.TryGetValue(key, out var slot) || slot.State != SlotState.Releasing) return false;
            slots.Remove(key);
            releasingCount--;
            returnToPool(slot.Asset, slot.Instance);
            return true;
        }

        public int FlushReleases()
        {
            keysScratch.Clear();
            foreach (var kv in slots)
            {
                if (kv.Value.State == SlotState.Releasing) keysScratch.Add(kv.Key);
            }
            for (var i = 0; i < keysScratch.Count; i++) CompleteRelease(keysScratch[i]);
            return keysScratch.Count;
        }

        public void Clear()
        {
            desiredScratch.Clear();
            ApplyDiff();
            FlushReleases();
            cancelledHandles.Clear();
        }

        private void AddDesiredChecked(DesiredAsset<TKey, TAsset> item)
        {
            if (item.Key is null) throw new ArgumentException("Key must be non-null", nameof(item));
            if (item.Asset is null) throw new ArgumentException("Asset must be non-null", nameof(item));
            if (!desiredScratch.TryAdd(item.Key, item.Asset))
            {
                throw new ArgumentException($"Duplicate key '{item.Key}' in desired set", nameof(item));
            }
        }

        private void ApplyDiff()
        {
            keysScratch.Clear();
            foreach (var key in slots.Keys) keysScratch.Add(key);

            for (var i = 0; i < keysScratch.Count; i++)
            {
                var key = keysScratch[i];
                var slot = slots[key];
                var stillDesired = desiredScratch.TryGetValue(key, out var desiredAsset);
                var sameAsset = stillDesired && assetComparer.Equals(slot.Asset, desiredAsset!);

                if (sameAsset)
                {
                    if (slot.State == SlotState.Releasing)
                    {
                        slots[key] = new ReconcileSlot<TKey, TAsset, THandle, TInstance>(key, slot.Asset, SlotState.Ready, default!, slot.Instance);
                        releasingCount--;
                        readyCount++;
                    }
                    continue;
                }

                switch (slot.State)
                {
                    case SlotState.Loading:
                        loadingHandleToKey.Remove(slot.Handle);
                        cancelledHandles[slot.Handle] = slot.Asset;
                        slots.Remove(key);
                        pendingLoads--;
                        cancelLoad(slot.Handle);
                        break;

                    case SlotState.Ready:
                        readyCount--;
                        slots[key] = new ReconcileSlot<TKey, TAsset, THandle, TInstance>(key, slot.Asset, SlotState.Releasing, default!, slot.Instance);
                        releasingCount++;
                        if (!deferRelease || stillDesired)
                        {
                            CompleteRelease(key);
                        }
                        break;

                    case SlotState.Releasing:
                        if (!deferRelease || stillDesired)
                        {
                            CompleteRelease(key);
                        }
                        break;
                }
            }

            foreach (var kv in desiredScratch)
            {
                if (slots.ContainsKey(kv.Key)) continue;

                if (tryAcquireFromPool != null && tryAcquireFromPool(kv.Value, out var pooled))
                {
                    slots[kv.Key] = new ReconcileSlot<TKey, TAsset, THandle, TInstance>(kv.Key, kv.Value, SlotState.Ready, default!, pooled);
                    readyCount++;
                }
                else
                {
                    syncCompleted = false;
                    syncFailed = false;
                    inStartLoad = true;
                    THandle handle;
                    try
                    {
                        handle = startLoad(kv.Key, kv.Value);
                    }
                    finally
                    {
                        inStartLoad = false;
                    }

                    if (syncCompleted && EqualityComparer<THandle>.Default.Equals(handle, syncHandle))
                    {
                        slots[kv.Key] = new ReconcileSlot<TKey, TAsset, THandle, TInstance>(kv.Key, kv.Value, SlotState.Ready, default!, syncInstance);
                        readyCount++;
                        syncInstance = default!;
                        syncHandle = default!;
                    }
                    else if (syncFailed && EqualityComparer<THandle>.Default.Equals(handle, syncHandle))
                    {
                        syncHandle = default!;
                    }
                    else
                    {
                        syncInstance = default!;
                        syncHandle = default!;
                        slots[kv.Key] = new ReconcileSlot<TKey, TAsset, THandle, TInstance>(kv.Key, kv.Value, SlotState.Loading, handle, default!);
                        loadingHandleToKey[handle] = kv.Key;
                        pendingLoads++;
                    }
                }
            }
        }
    }
}
