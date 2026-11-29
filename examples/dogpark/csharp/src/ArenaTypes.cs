using System;
using System.Runtime.InteropServices;

namespace Dogpark
{
    public enum CommandKind
    {
        Move = 0,
        ToggleDoor = 1,
        BufferAttack = 2,
        StartChannel = 3,
        InterruptChannel = 4,
        TriggerAura = 5,
        SwapSkin = 6
    }

    public enum ComboPhase
    {
        Idle = 0,
        Windup = 1,
        Active = 2,
        Recover = 3
    }

    public enum SlotKey
    {
        Hero = 0,
        DoorGate = 1,
        AuraFx = 2,
        ChannelFx = 3
    }

    public enum AssetKind
    {
        HeroV1 = 1,
        HeroV2 = 2,
        HeroV3 = 3,
        DoorClosed = 10,
        DoorOpen = 11,
        BurnAuraFx = 20,
        BarrierChannelFx = 30
    }

    public readonly struct ArenaCommand
    {
        public readonly CommandKind Kind;
        public readonly double DirX;
        public readonly double DirZ;
        public readonly int Arg;

        public ArenaCommand(CommandKind kind, double dirX = 0.0, double dirZ = 0.0, int arg = 0)
        {
            Kind = kind;
            DirX = dirX;
            DirZ = dirZ;
            Arg = arg;
        }
    }

    public readonly struct ArenaData
    {
        public readonly int InitHeroHp;
        public readonly int InitDummyHp;
        public readonly double BaseAttackPower;
        public readonly double FlatBonus;
        public readonly double PowerScale;
        public readonly double ArmorMitigation;
        public readonly double DamageCap;
        public readonly double MoveSpeed;
        public readonly double ArenaMinX;
        public readonly double ArenaMaxX;
        public readonly double ArenaHalfZ;
        public readonly double DoorX;
        public readonly double DoorHalfZ;
        public readonly int WindupTicks;
        public readonly int ActiveTicks;
        public readonly int RecoverTicks;
        public readonly int CooldownTicks;
        public readonly int BufferWindowTicks;
        public readonly int AuraDurationTicks;
        public readonly int AuraPeriodTicks;
        public readonly int ChannelDurationTicks;
        public readonly double CameraFrequency;
        public readonly double CameraDamping;
        public readonly double CameraResponse;
        public readonly double CameraPrecision;
        public readonly double Dt;

        public ArenaData(
            int initHeroHp,
            int initDummyHp,
            double baseAttackPower,
            double flatBonus,
            double powerScale,
            double armorMitigation,
            double damageCap,
            double moveSpeed,
            double arenaMinX,
            double arenaMaxX,
            double arenaHalfZ,
            double doorX,
            double doorHalfZ,
            int windupTicks,
            int activeTicks,
            int recoverTicks,
            int cooldownTicks,
            int bufferWindowTicks,
            int auraDurationTicks,
            int auraPeriodTicks,
            int channelDurationTicks,
            double cameraFrequency,
            double cameraDamping,
            double cameraResponse,
            double cameraPrecision,
            double dt)
        {
            InitHeroHp = initHeroHp;
            InitDummyHp = initDummyHp;
            BaseAttackPower = baseAttackPower;
            FlatBonus = flatBonus;
            PowerScale = powerScale;
            ArmorMitigation = armorMitigation;
            DamageCap = damageCap;
            MoveSpeed = moveSpeed;
            ArenaMinX = arenaMinX;
            ArenaMaxX = arenaMaxX;
            ArenaHalfZ = arenaHalfZ;
            DoorX = doorX;
            DoorHalfZ = doorHalfZ;
            WindupTicks = windupTicks;
            ActiveTicks = activeTicks;
            RecoverTicks = recoverTicks;
            CooldownTicks = cooldownTicks;
            BufferWindowTicks = bufferWindowTicks;
            AuraDurationTicks = auraDurationTicks;
            AuraPeriodTicks = auraPeriodTicks;
            ChannelDurationTicks = channelDurationTicks;
            CameraFrequency = cameraFrequency;
            CameraDamping = cameraDamping;
            CameraResponse = cameraResponse;
            CameraPrecision = cameraPrecision;
            Dt = dt;
        }

        public static ArenaData Default => new(
            initHeroHp: 120,
            initDummyHp: 300,
            baseAttackPower: 40.0,
            flatBonus: 8.0,
            powerScale: 1.25,
            armorMitigation: 10.0,
            damageCap: 95.0,
            moveSpeed: 5.0,
            arenaMinX: 0.0,
            arenaMaxX: 9.0,
            arenaHalfZ: 3.0,
            doorX: 4.0,
            doorHalfZ: 1.0,
            windupTicks: 1,
            activeTicks: 1,
            recoverTicks: 1,
            cooldownTicks: 2,
            bufferWindowTicks: 4,
            auraDurationTicks: 6,
            auraPeriodTicks: 2,
            channelDurationTicks: 5,
            cameraFrequency: 2.5,
            cameraDamping: 1.0,
            cameraResponse: 0.0,
            cameraPrecision: 0.02,
            dt: 0.1);
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct ArenaState : IEquatable<ArenaState>
    {
        public int Tick;
        public double HeroX;
        public double HeroZ;
        public double HeroVelX;
        public double HeroVelZ;
        public int DoorOpen;
        public int DoorBlockedCount;

        public int HeroHp;
        public int DummyHp;
        public double TotalDamageDealt;
        public int ComboHits;

        public ComboPhase Phase;
        public int PhaseElapsed;
        public int CooldownRemaining;

        public int AuraActive;
        public int AuraRemaining;
        public int AuraPeriodCounter;

        public int ChannelActive;
        public int ChannelRemaining;

        public int BufAttackExpire;
        public int BufChannelExpire;

        public int PulseCount;
        public int TransitionCount;
        public int CompletedCount;
        public int InterruptedCount;
        public int BarrierBlockedCount;

        public double CameraX;
        public double CameraVelX;
        public double CameraTargetX;
        public int CameraSettled;

        public int SkinTier;
        public uint Checksum;

        public bool Equals(ArenaState other) =>
            Tick == other.Tick &&
            HeroX == other.HeroX &&
            HeroZ == other.HeroZ &&
            HeroVelX == other.HeroVelX &&
            HeroVelZ == other.HeroVelZ &&
            DoorOpen == other.DoorOpen &&
            DoorBlockedCount == other.DoorBlockedCount &&
            HeroHp == other.HeroHp &&
            DummyHp == other.DummyHp &&
            TotalDamageDealt == other.TotalDamageDealt &&
            ComboHits == other.ComboHits &&
            Phase == other.Phase &&
            PhaseElapsed == other.PhaseElapsed &&
            CooldownRemaining == other.CooldownRemaining &&
            AuraActive == other.AuraActive &&
            AuraRemaining == other.AuraRemaining &&
            AuraPeriodCounter == other.AuraPeriodCounter &&
            ChannelActive == other.ChannelActive &&
            ChannelRemaining == other.ChannelRemaining &&
            BufAttackExpire == other.BufAttackExpire &&
            BufChannelExpire == other.BufChannelExpire &&
            PulseCount == other.PulseCount &&
            TransitionCount == other.TransitionCount &&
            CompletedCount == other.CompletedCount &&
            InterruptedCount == other.InterruptedCount &&
            BarrierBlockedCount == other.BarrierBlockedCount &&
            CameraX == other.CameraX &&
            CameraVelX == other.CameraVelX &&
            CameraTargetX == other.CameraTargetX &&
            CameraSettled == other.CameraSettled &&
            SkinTier == other.SkinTier &&
            Checksum == other.Checksum;

        public override bool Equals(object? obj) => obj is ArenaState other && Equals(other);

        public override int GetHashCode() => HashCode.Combine(Tick, Checksum, DummyHp, ComboHits, DoorOpen, SkinTier);
    }
}
