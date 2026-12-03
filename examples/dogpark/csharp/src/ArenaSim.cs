using System;
using Dog.Sim;
using Dynamics;

namespace Dogpark
{
    public sealed class ArenaSim : ILinearSim<ArenaState, ArenaCommand, ArenaData>
    {
        public int StepsPerSecond => 10;

        public ArenaState Init(in ArenaData data)
        {
            var state = new ArenaState
            {
                Tick = 0,
                HeroX = 1.5,
                HeroZ = 0.0,
                HeroVelX = 0.0,
                HeroVelZ = 0.0,
                DoorOpen = 0,
                DoorBlockedCount = 0,
                HeroHp = data.InitHeroHp,
                DummyHp = data.InitDummyHp,
                TotalDamageDealt = 0.0,
                ComboHits = 0,
                Phase = ComboPhase.Idle,
                PhaseElapsed = 0,
                CooldownRemaining = 0,
                AuraActive = 0,
                AuraRemaining = 0,
                AuraPeriodCounter = 0,
                ChannelActive = 0,
                ChannelRemaining = 0,
                BufAttackExpire = -1,
                BufChannelExpire = -1,
                PulseCount = 0,
                TransitionCount = 0,
                CompletedCount = 0,
                InterruptedCount = 0,
                BarrierBlockedCount = 0,
                CameraX = 1.5,
                CameraVelX = 0.0,
                CameraTargetX = 1.5,
                CameraSettled = 1,
                SkinTier = 0,
                Checksum = 0
            };
            state.Checksum = ComputeChecksum(in state);
            return state;
        }

        public void Step(ref ArenaState state, ReadOnlySpan<ArenaCommand> commands, in ArenaData data)
        {
            int currentTick = state.Tick;
            if (state.BufAttackExpire <= currentTick) state.BufAttackExpire = -1;
            if (state.BufChannelExpire <= currentTick) state.BufChannelExpire = -1;

            double moveX = 0.0;
            double moveZ = 0.0;
            for (int i = 0; i < commands.Length; i++)
            {
                var cmd = commands[i];
                switch (cmd.Kind)
                {
                    case CommandKind.Move:
                        moveX = cmd.DirX;
                        moveZ = cmd.DirZ;
                        break;
                    case CommandKind.ToggleDoor:
                        state.DoorOpen = state.DoorOpen == 0 ? 1 : 0;
                        break;
                    case CommandKind.BufferAttack:
                        state.BufAttackExpire = currentTick + data.BufferWindowTicks;
                        break;
                    case CommandKind.StartChannel:
                        state.BufChannelExpire = currentTick + data.BufferWindowTicks;
                        break;
                    case CommandKind.InterruptChannel:
                        if (state.ChannelActive != 0)
                        {
                            state.ChannelActive = 0;
                            state.ChannelRemaining = 0;
                            state.InterruptedCount += 1;
                        }
                        break;
                    case CommandKind.TriggerAura:
                        state.AuraActive = 1;
                        state.AuraRemaining = data.AuraDurationTicks;
                        state.AuraPeriodCounter = 0;
                        break;
                    case CommandKind.SwapSkin:
                        state.SkinTier = cmd.Arg;
                        break;
                }
            }

            if (state.Phase == ComboPhase.Idle && state.CooldownRemaining == 0 && state.BufAttackExpire > currentTick)
            {
                state.BufAttackExpire = -1;
                state.Phase = ComboPhase.Windup;
                state.PhaseElapsed = 0;
            }
            if (state.ChannelActive == 0 && state.BufChannelExpire > currentTick)
            {
                state.BufChannelExpire = -1;
                state.ChannelActive = 1;
                state.ChannelRemaining = data.ChannelDurationTicks;
            }

            bool fireComboSlash = false;
            switch (state.Phase)
            {
                case ComboPhase.Windup:
                    state.PhaseElapsed += 1;
                    if (state.PhaseElapsed >= data.WindupTicks)
                    {
                        state.Phase = ComboPhase.Active;
                        state.PhaseElapsed = 0;
                        state.TransitionCount += 1;
                        fireComboSlash = true;
                    }
                    break;
                case ComboPhase.Active:
                    state.PhaseElapsed += 1;
                    if (state.PhaseElapsed >= data.ActiveTicks)
                    {
                        state.Phase = ComboPhase.Recover;
                        state.PhaseElapsed = 0;
                        state.TransitionCount += 1;
                    }
                    break;
                case ComboPhase.Recover:
                    state.PhaseElapsed += 1;
                    if (state.PhaseElapsed >= data.RecoverTicks)
                    {
                        state.Phase = ComboPhase.Idle;
                        state.PhaseElapsed = 0;
                        state.CompletedCount += 1;
                        state.CooldownRemaining = data.CooldownTicks;
                    }
                    break;
                case ComboPhase.Idle:
                    if (state.CooldownRemaining > 0) state.CooldownRemaining -= 1;
                    break;
            }

            bool fireAuraPulse = false;
            if (state.AuraActive != 0)
            {
                state.AuraPeriodCounter += 1;
                if (state.AuraPeriodCounter >= data.AuraPeriodTicks)
                {
                    state.AuraPeriodCounter = 0;
                    state.PulseCount += 1;
                    fireAuraPulse = true;
                }
                state.AuraRemaining -= 1;
                if (state.AuraRemaining <= 0)
                {
                    state.AuraActive = 0;
                    state.AuraRemaining = 0;
                    state.AuraPeriodCounter = 0;
                    state.CompletedCount += 1;
                }
            }

            if (state.ChannelActive != 0)
            {
                state.ChannelRemaining -= 1;
                if (state.ChannelRemaining <= 0)
                {
                    state.ChannelActive = 0;
                    state.ChannelRemaining = 0;
                    state.CompletedCount += 1;
                }
            }

            if (fireComboSlash)
            {
                double slashDmg = ComputeSlashDamage(in data);
                double sparkDmg = ComputeSparkDamage(slashDmg, in data);
                ApplyDamage(ref state, slashDmg + sparkDmg);
                state.ComboHits += 1;
            }
            if (fireAuraPulse)
            {
                if (state.ChannelActive != 0)
                {
                    state.BarrierBlockedCount += 1;
                }
                else
                {
                    double burnDmg = ComputeBurnDamage(in data);
                    ApplyDamage(ref state, burnDmg);
                }
            }

            StepArenaMovement(ref state, moveX, moveZ, in data);
            StepCameraDynamics(ref state, in data);

            state.Tick += 1;
            state.Checksum = ComputeChecksum(in state);
        }

        public ArenaState Clone(in ArenaState state) => state;

        private static double ComputeSlashDamage(in ArenaData data)
        {
            double raw = (data.BaseAttackPower + data.FlatBonus) * data.PowerScale - data.ArmorMitigation;
            double scaled = raw * 1.1 + 3.0;
            return Math.Clamp(scaled, 1.0, data.DamageCap);
        }

        private static double ComputeSparkDamage(double primaryDamage, in ArenaData data) =>
            Math.Clamp(primaryDamage * 0.25, 1.0, data.DamageCap);

        private static double ComputeBurnDamage(in ArenaData data) =>
            Math.Clamp(12.0 * 1.5, 1.0, data.DamageCap);

        private static void ApplyDamage(ref ArenaState state, double damage)
        {
            state.TotalDamageDealt += damage;
            int rounded = (int)Math.Round(damage, MidpointRounding.AwayFromZero);
            state.DummyHp = Math.Max(0, state.DummyHp - rounded);
        }

        private static void StepArenaMovement(ref ArenaState state, double moveX, double moveZ, in ArenaData data)
        {
            double lenSq = moveX * moveX + moveZ * moveZ;
            if (lenSq > 1.0)
            {
                double invLen = 1.0 / Math.Sqrt(lenSq);
                moveX *= invLen;
                moveZ *= invLen;
            }
            double vx = moveX * data.MoveSpeed;
            double vz = moveZ * data.MoveSpeed;
            double nextX = Math.Clamp(state.HeroX + vx * data.Dt, data.ArenaMinX, data.ArenaMaxX);
            double nextZ = Math.Clamp(state.HeroZ + vz * data.Dt, -data.ArenaHalfZ, data.ArenaHalfZ);

            bool crossingDoor =
                (state.HeroX <= data.DoorX && nextX > data.DoorX) ||
                (state.HeroX >= data.DoorX && nextX < data.DoorX);
            if (crossingDoor && (state.DoorOpen == 0 || Math.Abs(nextZ) > data.DoorHalfZ))
            {
                nextX = data.DoorX;
                vx = 0.0;
                state.DoorBlockedCount += 1;
            }

            state.HeroX = nextX;
            state.HeroZ = nextZ;
            state.HeroVelX = vx;
            state.HeroVelZ = vz;
        }

        private static void StepCameraDynamics(ref ArenaState state, in ArenaData data)
        {
            var camDef = new DynamicsDef(data.CameraFrequency, data.CameraDamping, data.CameraResponse);
            var camPrecision = new DynamicsPrecision(data.CameraPrecision);
            double prevTarget = state.CameraTargetX;
            double nextTarget = state.HeroX;
            double deltaTarget = nextTarget - prevTarget;
            var camState = new DynamicsState(state.CameraX, state.CameraVelX);
            camState = DynamicsFilter.Kick(in camState, deltaTarget, in camDef);
            double inputVelX = data.Dt > 0.0 ? deltaTarget / data.Dt : 0.0;
            var camInput = new DynamicsState(nextTarget, inputVelX);
            camState = DynamicsFilter.Step(in camInput, in camState, in camDef, data.Dt);
            bool settled = DynamicsRest.TryStop(in camState, nextTarget, in camDef, in camPrecision, out var snappedCam);
            state.CameraX = snappedCam.Value;
            state.CameraVelX = snappedCam.Velocity;
            state.CameraTargetX = nextTarget;
            state.CameraSettled = settled ? 1 : 0;
        }

        private static uint ComputeChecksum(in ArenaState s)
        {
            unchecked
            {
                long q(double v) => (long)Math.Round(v * 1000000.0, MidpointRounding.AwayFromZero);
                long[] vals =
                {
                    s.Tick, q(s.HeroX), q(s.HeroZ), q(s.HeroVelX), q(s.HeroVelZ),
                    s.DoorOpen, s.DoorBlockedCount, s.HeroHp, s.DummyHp,
                    q(s.TotalDamageDealt), s.ComboHits, (long)s.Phase, s.PhaseElapsed, s.CooldownRemaining,
                    s.AuraActive, s.ChannelActive, s.PulseCount, s.TransitionCount,
                    s.CompletedCount, s.InterruptedCount, s.BarrierBlockedCount,
                    q(s.CameraX), s.CameraSettled, s.SkinTier
                };
                uint h = 2166136261u;
                for (int i = 0; i < vals.Length; i++)
                {
                    ulong u = (ulong)vals[i];
                    h ^= (uint)(u & 0xffffffffUL);
                    h *= 16777619u;
                    h ^= (uint)(u >> 32);
                    h *= 16777619u;
                }
                return h;
            }
        }
    }
}
