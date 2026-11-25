#nullable enable
using System;
using System.Collections.Generic;
using BlackboxSpatial;
using Dog.Sim;
using Dynamics;

namespace BlackboxArena;

public readonly record struct CameraInput(Vec3 TargetPos, double DashKickX, double Dt);

public readonly record struct CameraMemory(DynamicsState X, DynamicsState Y, DynamicsState Z, bool Settled);

public readonly record struct CameraOutput(Vec3 Pos, bool Settled);

/// <summary>
/// Shell-side view projection layer using Dynamics second-order filter + RingWindow/LayerWindow
/// completely outside ArenaState.
/// </summary>
public sealed class CameraFollowLayer : ILayer<CameraMemory, CameraInput, CameraOutput>
{
    private readonly DynamicsDef def;
    private readonly DynamicsPrecision precision;
    private readonly Vec3 initialPos;

    public CameraFollowLayer(Vec3 initialPos, DynamicsDef? def = null, DynamicsPrecision? precision = null)
    {
        this.initialPos = initialPos;
        this.def = def ?? new DynamicsDef(5.0, 1.0, 1.0);
        this.precision = precision ?? new DynamicsPrecision(1e-3);
    }

    public CameraMemory Init => new(
        new DynamicsState(initialPos.X, 0.0),
        new DynamicsState(initialPos.Y, 0.0),
        new DynamicsState(initialPos.Z, 0.0),
        false);

    public CameraMemory Step(CameraMemory memory, CameraInput input)
    {
        var mx0 = memory.X;
        var my0 = memory.Y;
        var mz0 = memory.Z;
        var mx = input.DashKickX != 0.0
            ? DynamicsFilter.Kick(in mx0, input.DashKickX, in def)
            : mx0;

        var nx = DynamicsFilter.Step(new DynamicsState(input.TargetPos.X, 0.0), in mx, in def, input.Dt);
        var ny = DynamicsFilter.Step(new DynamicsState(input.TargetPos.Y, 0.0), in my0, in def, input.Dt);
        var nz = DynamicsFilter.Step(new DynamicsState(input.TargetPos.Z, 0.0), in mz0, in def, input.Dt);

        bool sx = DynamicsRest.TryStop(in nx, input.TargetPos.X, in def, in precision, out var rx);
        bool sy = DynamicsRest.TryStop(in ny, input.TargetPos.Y, in def, in precision, out var ry);
        bool sz = DynamicsRest.TryStop(in nz, input.TargetPos.Z, in def, in precision, out var rz);
        return new CameraMemory(rx, ry, rz, sx && sy && sz);
    }

    public CameraOutput Out(CameraMemory memory) =>
        new(new Vec3(memory.X.Value, memory.Y.Value, memory.Z.Value), memory.Settled);
}

public static class ArenaViewProjector
{
    public static void CollectDesiredAssets(in ArenaState state, List<DesiredAsset> desired)
    {
        desired.Clear();
        desired.Add(new DesiredAsset("player", "char/knight"));
        desired.Add(new DesiredAsset("door", state.DoorUnlocked != 0 ? "env/door_open" : "env/door_closed"));
        if (state.E0.Alive != 0) desired.Add(new DesiredAsset("enemy_0", "char/golem_thorns"));
        if (state.E1.Alive != 0) desired.Add(new DesiredAsset("enemy_1", "char/golem"));
        if (state.E2.Alive != 0) desired.Add(new DesiredAsset("enemy_2", "char/golem"));
        if (state.LastStepHadDashImpulse != 0) desired.Add(new DesiredAsset("fx_slash", "vfx/dash_slash"));
    }
}
