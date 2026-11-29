using System;
using System.Collections.Generic;
using Dog.Sim;
using Dynamics;

namespace Dogpark
{
    public readonly struct CameraMemory
    {
        public readonly int Samples;
        public readonly DynamicsState FilterState;
        public readonly double TargetX;
        public readonly int SettledCount;

        public CameraMemory(int samples, DynamicsState filterState, double targetX, int settledCount)
        {
            Samples = samples;
            FilterState = filterState;
            TargetX = targetX;
            SettledCount = settledCount;
        }
    }

    public readonly struct CameraView : IEquatable<CameraView>
    {
        public readonly int Samples;
        public readonly double LatestX;
        public readonly double LatestVelX;
        public readonly int SettledCount;

        public CameraView(int samples, double latestX, double latestVelX, int settledCount)
        {
            Samples = samples;
            LatestX = latestX;
            LatestVelX = latestVelX;
            SettledCount = settledCount;
        }

        public bool Equals(CameraView other) =>
            Samples == other.Samples &&
            LatestX == other.LatestX &&
            LatestVelX == other.LatestVelX &&
            SettledCount == other.SettledCount;

        public override bool Equals(object? obj) => obj is CameraView other && Equals(other);
        public override int GetHashCode() => HashCode.Combine(Samples, LatestX, LatestVelX, SettledCount);
    }

    public sealed class ArenaCameraLayer : ILayer<CameraMemory, ArenaState, CameraView>
    {
        private readonly DynamicsDef def;
        private readonly DynamicsPrecision precision;
        private readonly double dt;

        public ArenaCameraLayer(double frequency, double damping, double response, double maximumError, double dt)
        {
            def = new DynamicsDef(frequency, damping, response);
            precision = new DynamicsPrecision(maximumError);
            this.dt = dt;
        }

        public CameraMemory Init => new(0, new DynamicsState(0.0, 0.0), 0.0, 0);

        public CameraMemory Step(CameraMemory memory, ArenaState input)
        {
            if (memory.Samples == 0)
            {
                return new CameraMemory(1, new DynamicsState(input.HeroX, 0.0), input.HeroX, 1);
            }
            double delta = input.HeroX - memory.TargetX;
            var kicked = DynamicsFilter.Kick(in memory.FilterState, delta, in def);
            var targetState = new DynamicsState(input.HeroX, dt > 0.0 ? delta / dt : 0.0);
            var stepped = DynamicsFilter.Step(in targetState, in kicked, in def, dt);
            bool stopped = DynamicsRest.TryStop(in stepped, input.HeroX, in def, in precision, out var snapped);
            return new CameraMemory(memory.Samples + 1, snapped, input.HeroX, memory.SettledCount + (stopped ? 1 : 0));
        }

        public CameraView Out(CameraMemory memory) =>
            new(memory.Samples, memory.FilterState.Value, memory.FilterState.Velocity, memory.SettledCount);
    }

    public static class ArenaProjection
    {
        public static List<DesiredAsset<SlotKey, AssetKind>> DesiredForState(in ArenaState state)
        {
            var heroAsset = state.SkinTier switch
            {
                0 => AssetKind.HeroV1,
                1 => AssetKind.HeroV2,
                _ => AssetKind.HeroV3
            };
            var list = new List<DesiredAsset<SlotKey, AssetKind>>(4)
            {
                new(SlotKey.Hero, heroAsset),
                new(SlotKey.DoorGate, state.DoorOpen != 0 ? AssetKind.DoorOpen : AssetKind.DoorClosed)
            };
            if (state.AuraActive != 0) list.Add(new DesiredAsset<SlotKey, AssetKind>(SlotKey.AuraFx, AssetKind.BurnAuraFx));
            if (state.ChannelActive != 0) list.Add(new DesiredAsset<SlotKey, AssetKind>(SlotKey.ChannelFx, AssetKind.BarrierChannelFx));
            return list;
        }
    }
}
