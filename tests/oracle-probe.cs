using System;
using System.Collections.Generic;
using System.Linq;
using System.Text.Json;
using Dog.Sim;

public readonly struct DemoState
{
    public DemoState(int tick, int x, int hp) { Tick = tick; X = x; Hp = hp; }
    public int Tick { get; }
    public int X { get; }
    public int Hp { get; }
}

public sealed class DemoSim : ILinearSim<DemoState, int, int>
{
    public int StepsPerSecond => 60;
    public DemoState Init(in int data) => new DemoState(0, 0, data);
    public void Step(ref DemoState state, ReadOnlySpan<int> commands, in int data)
    {
        var dx = 0;
        for (var i = 0; i < commands.Length; i++) dx += commands[i];
        state = new DemoState(state.Tick + 1, state.X + dx, state.Tick % 5 == 0 ? state.Hp - 1 : state.Hp);
    }
    public DemoState Clone(in DemoState state) => state;
}

public static class Program
{
    private sealed class Fx
    {
        public string Kind = "";
        public int Handle;
        public string Asset = "";
        public int Instance;
    }

    private static int[] Batch(int t) => t % 3 == 0 ? Array.Empty<int>() : new[] { t, (t % 7) - 3 };
    private static Dictionary<string, object?> Obj() => new Dictionary<string, object?>();
    private static List<object?> Arr() => new List<object?>();

    private static object StateJson(DemoState s) { var o = Obj(); o["tick"] = s.Tick; o["x"] = s.X; o["hp"] = s.Hp; return o; }

    private static object LogJson()
    {
        var log = Log<int>.Empty;
        for (var t = 0; t < 135; t++) log = log.Append(Batch(t));
        var probes = Arr();
        foreach (var t in new[] { 0, 1, 63, 64, 65, 127, 128, 129, 134, 135 })
        {
            var item = Obj();
            item["tick"] = t;
            item["commands"] = t < log.Count ? log.TickArray(t).ToArray() : null;
            probes.Add(item);
        }
        var outObj = Obj();
        outObj["count"] = log.Count;
        outObj["chunks"] = log.Count / 64;
        outObj["tailSize"] = log.Count % 64;
        outObj["probes"] = probes;
        return outObj;
    }

    private static object SlotJson(ReconcileSlot<string, string, int, int> sl)
    {
        var o = Obj();
        o["key"] = sl.Key;
        o["asset"] = sl.Asset;
        o["state"] = sl.State.ToString();
        o["handle"] = sl.Handle;
        o["instance"] = sl.Instance;
        return o;
    }

    private static object EffectJson(Fx fx)
    {
        var o = Obj();
        o["kind"] = fx.Kind;
        if (fx.Kind == "cancelLoad") o["handle"] = fx.Handle;
        else { o["asset"] = fx.Asset; o["instance"] = fx.Instance; }
        return o;
    }

    private static object Snapshot(int step, string op, Reconciler<string, string, int, int> r, List<Fx> all, int before, bool? ok = null)
    {
        var slots = Arr();
        foreach (var kv in r.Slots) slots.Add(SlotJson(kv.Value));
        var effects = Arr();
        for (var i = before; i < all.Count; i++) effects.Add(EffectJson(all[i]));
        var o = Obj();
        o["step"] = step;
        o["op"] = op;
        if (ok.HasValue) o["ok"] = ok.Value;
        o["pendingLoads"] = r.PendingLoads;
        o["readyCount"] = r.ReadyCount;
        o["releasingCount"] = r.ReleasingCount;
        o["isCaptureReady"] = r.IsCaptureReady;
        o["slotCount"] = r.Slots.Count;
        o["slots"] = slots;
        o["effects"] = effects;
        return o;
    }

    private static object ReconcileJson()
    {
        var pool = new Dictionary<string, List<int>>();
        var effects = new List<Fx>();
        int HandleFor(string asset) => asset == "HeroV1" ? 101 : asset == "HeroV2" ? 103 : asset == "HeroV3" ? 105 : asset == "ShieldFx" ? 102 : 104;
        void PushPool(string asset, int inst)
        {
            if (!pool.TryGetValue(asset, out var xs)) pool[asset] = xs = new List<int>();
            xs.Insert(0, inst);
        }
        var r = new Reconciler<string, string, int, int>(
            (key, asset) => HandleFor(asset),
            h => effects.Add(new Fx { Kind = "cancelLoad", Handle = h }),
            (asset, inst) => { effects.Add(new Fx { Kind = "returnToPool", Asset = asset, Instance = inst }); PushPool(asset, inst); },
            (string asset, out int inst) => {
                if (pool.TryGetValue(asset, out var xs) && xs.Count > 0) { inst = xs[0]; xs.RemoveAt(0); return true; }
                inst = 0; return false;
            },
            true);
        var steps = Arr();
        void Rec(string op, int step, Reconciler<string, string, int, int> rec, params (string key, string asset)[] desired)
        {
            var before = effects.Count;
            rec.Reconcile(desired.Select(x => new DesiredAsset<string, string>(x.key, x.asset)));
            steps.Add(Snapshot(step, op, rec, effects, before));
        }
        bool Op(int step, string op, Func<bool> fn)
        {
            var before = effects.Count;
            var ok = fn();
            steps.Add(Snapshot(step, op, r, effects, before, ok));
            return ok;
        }
        Rec("reconcile_hero_v1", 1, r, ("hero", "HeroV1"));
        Rec("reconcile_add_shield", 2, r, ("hero", "HeroV1"), ("shield", "ShieldFx"));
        Op(3, "complete_load_101", () => r.CompleteLoad(101, 1));
        Op(4, "complete_load_102", () => r.CompleteLoad(102, 2));
        Rec("reconcile_swap_hero_v2_add_turret", 5, r, ("hero", "HeroV2"), ("shield", "ShieldFx"), ("turret", "TurretMesh"));
        Rec("reconcile_seek_back_hero_v1", 6, r, ("hero", "HeroV1"));
        Op(7, "late_complete_cancelled_103", () => r.CompleteLoad(103, 3));
        Op(8, "late_complete_cancelled_104", () => r.CompleteLoad(104, 4));
        Rec("reconcile_revive_shield", 9, r, ("hero", "HeroV1"), ("shield", "ShieldFx"));
        Rec("reconcile_swap_hero_v3_reuse_turret", 10, r, ("hero", "HeroV3"), ("turret", "TurretMesh"));
        Op(11, "fail_load_105", () => r.FailLoad(105));
        {
            var before = effects.Count;
            var count = r.FlushReleases();
            steps.Add(Snapshot(12, "flush_releases_" + count, r, effects, before));
        }
        {
            var before = effects.Count;
            r.Clear();
            steps.Add(Snapshot(13, "clear", r, effects, before));
        }
        Reconciler<string, string, int, int>? sync = null;
        var syncEffects = new List<Fx>();
        sync = new Reconciler<string, string, int, int>(
            (key, asset) => {
                if (key == "hero") { sync!.CompleteLoad(501, 901); return 501; }
                sync!.FailLoad(502); return 502;
            },
            h => syncEffects.Add(new Fx { Kind = "cancelLoad", Handle = h }),
            (asset, inst) => syncEffects.Add(new Fx { Kind = "returnToPool", Asset = asset, Instance = inst }));
        {
            var before = syncEffects.Count;
            sync.Reconcile(new[] { new DesiredAsset<string, string>("hero", "HeroV1") });
            steps.Add(Snapshot(14, "sync_complete_in_startLoad", sync, syncEffects, before));
        }
        {
            var before = syncEffects.Count;
            sync.Reconcile(new[] { new DesiredAsset<string, string>("hero", "HeroV1"), new DesiredAsset<string, string>("shield", "ShieldFx") });
            steps.Add(Snapshot(15, "sync_fail_in_startLoad", sync, syncEffects, before));
        }
        return steps;
    }

    private static object SyncJson()
    {
        var sim = new DemoSim();
        var log = Log<int>.Empty;
        for (var t = 0; t < 200; t++) log = log.Append(Batch(t));
        var state = sim.Init(100);
        var cp = new CheckpointLog<DemoState, int>(64);
        cp.Reset(sim, 100, state);
        for (var t = 0; t < 200; t++)
        {
            var b = Batch(t);
            sim.Step(ref state, b, 100);
            cp.Append(b, sim.Clone(state));
        }
        var seek137 = cp.Seek(sim, 100, 137);
        cp.Rewind(70);
        var seek70 = cp.Seek(sim, 100, 70);
        var o = Obj();
        o["direct200"] = StateJson(state);
        o["seek137"] = StateJson(seek137);
        o["seek70"] = StateJson(seek70);
        return o;
    }

    public static void Main()
    {
        var outObj = Obj();
        outObj["logTrace"] = LogJson();
        outObj["reconcilerTrace"] = ReconcileJson();
        outObj["synctestTrace"] = SyncJson();
        Console.WriteLine(JsonSerializer.Serialize(outObj));
    }
}
