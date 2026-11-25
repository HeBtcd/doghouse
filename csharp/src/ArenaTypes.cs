#nullable enable
using System;
using System.Runtime.InteropServices;
using BlackboxSpatial;

namespace BlackboxArena;

public static class ArenaIds
{
    public const byte PlatformNone = 0;
    public const byte PlatformFloor = 1;
    public const byte PlatformStair1 = 2;
    public const byte PlatformStair2 = 3;
    public const byte PlatformStair3 = 4;
    public const byte PlatformStair4 = 5;
    public const byte PlatformWallPillar = 6;

    public const byte ActionNone = 0;
    public const byte ActionSlash = 1;

    public const byte OwnerPlayer = 1;
    public const byte OwnerEnemy0 = 2;
    public const byte OwnerEnemy1 = 3;
    public const byte OwnerEnemy2 = 4;

    public const byte PhaseNone = 0;
    public const byte PhasePlayerDashSlash = 1;
    public const byte PhasePlayerDashSlashCd = 2;
    public const byte PhasePlayerFury = 3;
    public const byte PhaseEnemy0Chan = 4;
    public const byte PhaseEnemy0ChanAura = 5;
    public const byte PhaseEnemy0Burn = 6;
    public const byte PhaseEnemy1Burn = 7;
    public const byte PhaseEnemy2Burn = 8;
    public const byte PhaseEnemy0Stun = 9;
    public const byte PhaseEnemy1Stun = 10;
    public const byte PhaseEnemy2Stun = 11;

    public const byte KindNone = 0;
    public const byte KindDashSlash = 1;
    public const byte KindCooldown = 2;
    public const byte KindBuff = 3;
    public const byte KindChannel = 4;
    public const byte KindChannelAura = 5;
    public const byte KindBurn = 6;
    public const byte KindStun = 7;

    public const byte StageNone = 0;
    public const byte StageWindup = 1;
    public const byte StageActive = 2;
    public const byte StageRecovery = 3;
    public const byte StageCasting = 4;
    public const byte StageTicking = 5;
    public const byte StageStunned = 6;
}

[StructLayout(LayoutKind.Sequential)]
public struct KccFlat
{
    public Vec3 Pos;
    public Vec3 Vel;
    public Vec3 GroundNormal;
    public double SlopeAngle;
    public byte Grounded;
    public byte PlatformId;
}

[StructLayout(LayoutKind.Sequential)]
public struct PlayerFlat
{
    public KccFlat Kcc;
    public Vec3 Facing;
    public double Hp;
    public double MaxHp;
    public double BaseAttackPower;
    public ulong TagsMask;
    public byte HasFuryBuff;
    public byte HasWeaponEnchant;
}

[StructLayout(LayoutKind.Sequential)]
public struct Waypoints6
{
    public Vec3 W0;
    public Vec3 W1;
    public Vec3 W2;
    public Vec3 W3;
    public Vec3 W4;
    public Vec3 W5;

    public Vec3 Get(int index) => index switch
    {
        0 => W0,
        1 => W1,
        2 => W2,
        3 => W3,
        4 => W4,
        5 => W5,
        _ => Vec3.Zero
    };

    public void Set(int index, Vec3 val)
    {
        switch (index)
        {
            case 0: W0 = val; break;
            case 1: W1 = val; break;
            case 2: W2 = val; break;
            case 3: W3 = val; break;
            case 4: W4 = val; break;
            case 5: W5 = val; break;
        }
    }
}

[StructLayout(LayoutKind.Sequential)]
public struct EnemyFlat
{
    public Vec3 Pos;
    public Vec2 Vel;
    public double Hp;
    public double ArmorScale;
    public ulong TagsMask;
    public Waypoints6 Waypoints;
    public int WaypointCount;
    public int WaypointIndex;
    public byte Alive;
    public byte HasThorns;
}

[StructLayout(LayoutKind.Sequential)]
public struct PhaseSlot
{
    public int ElapsedTicks;
    public int DurationTicks;
    public int PeriodTicks;
    public int PeriodElapsed;
    public ulong TagsMask;
    public ulong InterruptMask;
    public int Stacks;
    public int MaxStacks;
    public byte Active;
    public byte IdCode;
    public byte OwnerCode;
    public byte ParentCode;
    public byte KindCode;
    public byte StageCode;
}

[StructLayout(LayoutKind.Sequential)]
public struct FixedPhases12
{
    public PhaseSlot P0;
    public PhaseSlot P1;
    public PhaseSlot P2;
    public PhaseSlot P3;
    public PhaseSlot P4;
    public PhaseSlot P5;
    public PhaseSlot P6;
    public PhaseSlot P7;
    public PhaseSlot P8;
    public PhaseSlot P9;
    public PhaseSlot P10;
    public PhaseSlot P11;

    public PhaseSlot Get(int index) => index switch
    {
        0 => P0, 1 => P1, 2 => P2, 3 => P3,
        4 => P4, 5 => P5, 6 => P6, 7 => P7,
        8 => P8, 9 => P9, 10 => P10, 11 => P11,
        _ => default
    };

    public void Set(int index, in PhaseSlot val)
    {
        switch (index)
        {
            case 0: P0 = val; break; case 1: P1 = val; break;
            case 2: P2 = val; break; case 3: P3 = val; break;
            case 4: P4 = val; break; case 5: P5 = val; break;
            case 6: P6 = val; break; case 7: P7 = val; break;
            case 8: P8 = val; break; case 9: P9 = val; break;
            case 10: P10 = val; break; case 11: P11 = val; break;
        }
    }
}

[StructLayout(LayoutKind.Sequential)]
public struct InputSlot
{
    public int ExpireTick;
    public byte Active;
    public byte ActionCode;
}

[StructLayout(LayoutKind.Sequential)]
public struct FixedInputs4
{
    public InputSlot I0;
    public InputSlot I1;
    public InputSlot I2;
    public InputSlot I3;

    public InputSlot Get(int index) => index switch
    {
        0 => I0, 1 => I1, 2 => I2, 3 => I3, _ => default
    };

    public void Set(int index, in InputSlot val)
    {
        switch (index)
        {
            case 0: I0 = val; break; case 1: I1 = val; break;
            case 2: I2 = val; break; case 3: I3 = val; break;
        }
    }
}

[StructLayout(LayoutKind.Sequential)]
public struct ArenaState
{
    public int Tick;
    public uint AreaMask;
    public PlayerFlat Player;
    public EnemyFlat E0;
    public EnemyFlat E1;
    public EnemyFlat E2;
    public FixedPhases12 Phases;
    public FixedInputs4 Inputs;
    public int SwitchToggleTick;
    public int BufferedSlashConsumedCount;
    public int SkillWindupCount;
    public int SkillActiveCount;
    public int SkillRecoveryCount;
    public int StunBlockedCastCount;
    public int ChannelInterruptCascadeCount;
    public int BurnPulseCount;
    public int BurnCompletedCount;
    public int IntentCueCount;
    public int LastPathPolyCount;
    public double TotalDamageDealt;
    public double TotalReflectedDamage;
    public double TotalBurnDamage;
    public double MinEnemySeparation;
    public double MaxPlayerHeight;
    public ulong LastTransitionHash;
    public byte DoorUnlocked;
    public byte LastStepHadDashImpulse;
}

public readonly record struct ArenaCommand(
    Vec3 MoveDir,
    bool Jump,
    bool ToggleSwitch,
    bool Slash,
    bool EnemyStartChannel,
    bool EnemyTryCastWhileStunned);
