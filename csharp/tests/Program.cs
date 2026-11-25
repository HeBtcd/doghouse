#nullable enable
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using BlackboxArena;
using BlackboxSpatial;
using Dog.Sim;

static class Program
{
    private static void Assert(bool cond, string msg)
    {
        if (!cond) throw new InvalidOperationException($"ASSERT FAILED: {msg}");
    }

    private static Log<ArenaCommand> BuildScenarioLog()
    {
        var log = Log<ArenaCommand>.Empty;
        var moveToCombat = new Vec3(6.5, 0.0, -4.0).Normalized();

        for (int t = 0; t < 300; t++)
        {
            Vec3 moveDir = Vec3.Zero;
            if (t < 60) moveDir = new Vec3(0.0, 0.0, 1.0);
            else if (t < 160) moveDir = moveToCombat;

            var cmd = new ArenaCommand(
                MoveDir: moveDir,
                Jump: false,
                ToggleSwitch: t == 60,
                Slash: t == 160 || t == 172,
                EnemyStartChannel: t == 142,
                EnemyTryCastWhileStunned: t == 175);

            log = log.Append(new[] { cmd });
        }
        return log;
    }

    private static void VerifyScenario300Ticks(ArenaSim sim, ArenaData data, Log<ArenaCommand> log)
    {
        int stateSize = Marshal.SizeOf<ArenaState>();
        var state = sim.Init(in data);

        var layer = new CameraFollowLayer(state.Player.Kcc.Pos);
        var camWindow = new LayerWindow<CameraMemory, CameraInput, CameraOutput>(layer, windowCapacity: 48);

        bool sawStairPlatform = false;
        int polyCountBeforeSwitch = 0;
        int polyCountAfterSwitch = 0;
        bool sawDoorRayBlocked = false;
        bool sawDoorRayOpen = false;
        Vec3 camPosAt59 = Vec3.Zero;

        for (int t = 0; t < 300; t++)
        {
            sim.Step(ref state, log.Prefix(t + 1).HeadSpan, in data);

            // Confirm ArenaState size never grows
            Assert(Marshal.SizeOf<ArenaState>() == stateSize, "ArenaState size must remain constant");

            // Feed Dynamics + RingWindow view layer outside State
            camWindow.Push(new CameraInput(
                state.Player.Kcc.Pos,
                state.LastStepHadDashImpulse != 0 ? 4.0 : 0.0,
                data.Dt));
            Assert(camWindow.Inputs.Count <= 48, $"RingWindow exceeded capacity: {camWindow.Inputs.Count}");
            var camOut = camWindow.Eval();

            if (t == 59)
            {
                sawStairPlatform = state.Player.Kcc.PlatformId == ArenaIds.PlatformStair4 && state.Player.Kcc.Pos.Y >= 0.99;
                polyCountBeforeSwitch = state.LastPathPolyCount;
                uint maskBlocked = state.DoorUnlocked != 0 ? 1u : 3u;
                var rayBlocked = data.Spatial.Raycast(new Vec3(1.0, 1.0, 2.0), new Vec3(1.0, 0.0, 0.0), 8.0, maskBlocked);
                sawDoorRayBlocked = rayBlocked.HasValue && rayBlocked.Value.BodyId == "door_leaf";
                camPosAt59 = camOut.Pos;
            }
            if (t == 65)
            {
                polyCountAfterSwitch = state.LastPathPolyCount;
                uint maskOpen = state.DoorUnlocked != 0 ? 1u : 3u;
                var rayOpen = data.Spatial.Raycast(new Vec3(1.0, 1.0, 2.0), new Vec3(1.0, 0.0, 0.0), 8.0, maskOpen);
                sawDoorRayOpen = !rayOpen.HasValue;
            }
        }

        // View-layer camera smoothing check (followed player up stairs & settled at end)
        var finalCam = camWindow.Eval();
        Assert(camPosAt59.Z > 3.0 && camPosAt59.Y > 0.3, $"Camera smoothing should track stairs: {camPosAt59}");
        Assert((finalCam.Pos - state.Player.Kcc.Pos).Length() < 0.1, $"Camera should settle near player: {finalCam.Pos} vs {state.Player.Kcc.Pos}");
        Assert(finalCam.Settled, "DynamicsRest.TryStop should settle camera when player stops");

        // 300-tick combat & spatial assertions
        Assert(state.Tick == 300, $"Expected Tick=300, got {state.Tick}");
        Assert(sawStairPlatform, "Player must climb stairs onto stair_4 (Y >= 0.99)");
        Assert(state.MaxPlayerHeight >= 0.99, $"Expected MaxPlayerHeight >= 0.99, got {state.MaxPlayerHeight}");
        Assert(state.DoorUnlocked == 1 && state.AreaMask == 3u && state.SwitchToggleTick == 60, "Door switch must flip AreaMask=3 at tick 60");
        Assert(sawDoorRayBlocked && sawDoorRayOpen, "BVH door_leaf layer mask must block before switch and open after");
        Assert(polyCountBeforeSwitch == 4 && polyCountAfterSwitch == 3,
            $"NavMesh must re-route from 4 polys (detour) to 3 polys (direct door) without re-bake; got {polyCountBeforeSwitch} -> {polyCountAfterSwitch}");
        Assert(state.MinEnemySeparation >= 2.0 * data.OrcaRadius - 0.05,
            $"ORCA min enemy separation violated: {state.MinEnemySeparation}");

        Assert(state.SkillWindupCount >= 2 && state.SkillActiveCount >= 2 && state.SkillRecoveryCount >= 2,
            $"Expected >=2 full windup->active->recovery cycles, got {state.SkillWindupCount}/{state.SkillActiveCount}/{state.SkillRecoveryCount}");
        Assert(state.BufferedSlashConsumedCount >= 1,
            $"Expected >=1 buffered slash consumed from Cadence input buffer, got {state.BufferedSlashConsumedCount}");
        Assert(state.ChannelInterruptCascadeCount == 2,
            $"Expected 2 interrupted phases (parent+child channel cascade), got {state.ChannelInterruptCascadeCount}");
        Assert(state.StunBlockedCastCount >= 1,
            $"Expected >=1 cast blocked by Status.Debuff.Stun, got {state.StunBlockedCastCount}");
        Assert(state.TotalDamageDealt > 0.0, $"Expected TotalDamageDealt > 0, got {state.TotalDamageDealt}");
        Assert(state.TotalReflectedDamage > 0.0, $"Expected thorns reflection damage > 0, got {state.TotalReflectedDamage}");
        Assert(state.IntentCueCount >= 4, $"Expected >=4 Ledger transition cues, got {state.IntentCueCount}");
        Assert(state.BurnPulseCount >= 4, $"Expected >=4 Burn DOT pulses, got {state.BurnPulseCount}");
        Assert(state.BurnCompletedCount >= 1, $"Expected Burn DOT to expire and complete, got {state.BurnCompletedCount}");

        // Confirm burn phases expired by tick 300
        for (int i = 0; i < 12; i++)
        {
            var p = state.Phases.Get(i);
            Assert(p.Active == 0, $"Expected all finite phases expired by tick 300, found active kind={p.KindCode}");
        }

        Console.WriteLine(
            $"[C# Scenario] Tick={state.Tick} MaxY={state.MaxPlayerHeight:F2} NavPolys={polyCountBeforeSwitch}->{polyCountAfterSwitch} " +
            $"MinSep={state.MinEnemySeparation:F3} Buffered={state.BufferedSlashConsumedCount} Cascade={state.ChannelInterruptCascadeCount} " +
            $"StunBlocked={state.StunBlockedCastCount} Dmg={state.TotalDamageDealt:F2} Reflect={state.TotalReflectedDamage:F2} " +
            $"BurnPulses={state.BurnPulseCount} Cues={state.IntentCueCount}");
    }

    private static void VerifyMidpointFlatSnapshotSynctest(ArenaSim sim, ArenaData data, Log<ArenaCommand> log)
    {
        var sync = Run.Synctest(
            sim,
            in data,
            log,
            (ArenaState s) => FlatSnapshot.Write(in s),
            (byte[] bytes) => FlatSnapshot.Read<ArenaState>(bytes));

        Assert(sync.Ok && sync.FirstDivergentTick == -1,
            $"Midpoint FlatSnapshot Run.Synctest failed at tick {sync.FirstDivergentTick}");

        // Negative test: corrupting midpoint snapshot must detect divergence at tick 150
        var lossy = Run.Synctest(
            sim,
            in data,
            log,
            (ArenaState s) =>
            {
                s.E0.Hp += 10.0;
                return FlatSnapshot.Write(in s);
            },
            (byte[] bytes) => FlatSnapshot.Read<ArenaState>(bytes));
        Assert(!lossy.Ok && lossy.FirstDivergentTick == 150,
            $"Corrupted midpoint snapshot must diverge at tick 150, got {lossy.FirstDivergentTick}");

        Console.WriteLine($"[C# Synctest] 300-tick midpoint FlatSnapshot Synctest bit-exact (StateBytes={Marshal.SizeOf<ArenaState>()}, negative check caught tick 150)");
    }

    private static void VerifyReconcilerViewIsolation(ArenaSim sim, ArenaData data, Log<ArenaCommand> log)
    {
        int nextHandle = 1;
        int nextInst = 1;
        var cancelledHandles = new List<int>();
        var pool = new Dictionary<string, Stack<string>>(StringComparer.Ordinal);
        var returnedToPool = new List<(string AssetId, string Inst)>();

        var reconciler = new Reconciler<int, string>(
            startLoad: (entityId, assetId) => nextHandle++,
            cancelLoad: handle => cancelledHandles.Add(handle),
            returnToPool: (assetId, inst) =>
            {
                returnedToPool.Add((assetId, inst));
                if (!pool.TryGetValue(assetId, out var stack))
                {
                    stack = new Stack<string>();
                    pool[assetId] = stack;
                }
                stack.Push(inst);
            },
            tryAcquireFromPool: (string assetId, out string inst) =>
            {
                if (pool.TryGetValue(assetId, out var stack) && stack.Count > 0)
                {
                    inst = stack.Pop();
                    return true;
                }
                inst = "";
                return false;
            });

        var desired = new List<DesiredAsset>();

        // 1. Seek to tick 164 (dash_slash active -> spawns fx_slash + open door + 3 enemies)
        var s164 = Run.Seek(sim, in data, log, 164);
        ArenaViewProjector.CollectDesiredAssets(in s164, desired);
        reconciler.Reconcile(desired);
        Assert(reconciler.PendingLoads == 6 && !reconciler.IsCaptureReady, "Initial reconcile must start 6 loads");

        // Complete player & door, leave fx_slash and enemy_2 in-flight
        reconciler.CompleteLoad(reconciler.Slots["player"].Handle, $"inst-{nextInst++}");
        reconciler.CompleteLoad(reconciler.Slots["door"].Handle, $"inst-{nextInst++}");
        int fxHandle = reconciler.Slots["fx_slash"].Handle;
        int e2Handle = reconciler.Slots["enemy_2"].Handle;

        // 2. Seek jump back to tick 10 (door closed, no fx_slash): cancels fx_slash and swaps door
        var s10 = Run.Seek(sim, in data, log, 10);
        ArenaViewProjector.CollectDesiredAssets(in s10, desired);
        reconciler.Reconcile(desired);
        Assert(cancelledHandles.Contains(fxHandle), "Seek jump must cancel in-flight fx_slash load");
        Assert(!reconciler.CompleteLoad(fxHandle, "stale-fx"), "Late CompleteLoad on cancelled handle must return false");
        Assert(returnedToPool.Count >= 1 && returnedToPool[^1].AssetId == "vfx/dash_slash", "Late cancelled instance must return to pool");
        Assert(reconciler.PendingLoads >= 1 && !reconciler.IsCaptureReady, "PendingLoads > 0 before remaining loads finish");

        // Complete all remaining loads -> PendingLoads == 0 capture fence
        var pendingHandles = new List<int>();
        foreach (var kv in reconciler.Slots)
        {
            if (kv.Value.State == SlotState.Loading) pendingHandles.Add(kv.Value.Handle);
        }
        foreach (var h in pendingHandles)
        {
            Assert(reconciler.CompleteLoad(h, $"inst-{nextInst++}"), $"CompleteLoad {h} should succeed");
        }
        Assert(reconciler.PendingLoads == 0 && reconciler.IsCaptureReady, "Reconciler must hit PendingLoads == 0 capture fence");

        // 3. Pool reuse: jump back to tick 164 where fx_slash is desired again -> reuses pooled vfx/dash_slash synchronously!
        string pooledFxInst = returnedToPool[^1].Inst;
        ArenaViewProjector.CollectDesiredAssets(in s164, desired);
        reconciler.Reconcile(desired);
        Assert(reconciler.Slots["fx_slash"].State == SlotState.Ready && reconciler.Slots["fx_slash"].Instance == pooledFxInst,
            "Pooled vfx/dash_slash instance must be reused synchronously");
        // Complete swapped open door load to hit fence again
        foreach (var kv in new List<KeyValuePair<string, ReconcileSlot<int, string>>>(reconciler.Slots))
        {
            if (kv.Value.State == SlotState.Loading)
            {
                reconciler.CompleteLoad(kv.Value.Handle, $"inst-{nextInst++}");
            }
        }
        Assert(reconciler.PendingLoads == 0 && reconciler.IsCaptureReady, "Capture fence PendingLoads == 0 after pool reuse");
        Assert(e2Handle > 0, "Sanity check");

        Console.WriteLine($"[C# Reconciler] Seek cancellation + pool reuse ({pooledFxInst}) + PendingLoads==0 fence passed");
    }

    public static int Main()
    {
        var sim = new ArenaSim();
        var data = ArenaWorld.CreateDefault();
        var log = BuildScenarioLog();

        VerifyScenario300Ticks(sim, data, log);
        VerifyMidpointFlatSnapshotSynctest(sim, data, log);
        VerifyReconcilerViewIsolation(sim, data, log);

        Console.WriteLine("BLACKBOX-ARENA C# ALL E2E CHECKS PASSED");
        return 0;
    }
}
