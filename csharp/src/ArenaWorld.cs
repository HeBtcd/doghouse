#nullable enable
using System;
using System.Collections.Generic;
using BlackboxSpatial;
using Cadence;
using Ledger;

namespace BlackboxArena;

public sealed class ArenaData
{
    public required World World { get; init; }
    public required ISpatialQuery Spatial { get; init; }
    public required NavMeshData NavMesh { get; init; }
    public required KccConfig PlayerKccConfig { get; init; }
    public required TagRegistry Tags { get; init; }
    public required StageRule[] StageRules { get; init; }
    public required Modifier[] PlayerModifiers { get; init; }
    public required FormulaOp[] AttackFormula { get; init; }
    public required Interceptor[] CombatInterceptors { get; init; }

    public ulong StunExactMask { get; init; }
    public ulong StunImpliedMask { get; init; }
    public ulong SkillMeleeMask { get; init; }
    public ulong DamagePhysicalMask { get; init; }
    public ulong DamageFireMask { get; init; }
    public ulong CueHitMask { get; init; }
    public ulong CueReflectMask { get; init; }
    public ulong CueBurnMask { get; init; }
    public ulong CueStunMask { get; init; }

    public double Dt { get; init; }
    public double OrcaRadius { get; init; }
    public double OrcaNeighborDist { get; init; }
    public double OrcaTimeHorizon { get; init; }
    public double OrcaMaxSpeed { get; init; }
    public double SlashRange { get; init; }
    public double BurnDamagePerPulse { get; init; }
}

public static class ArenaWorld
{
    public static ArenaData CreateDefault()
    {
        var materials = new[]
        {
            new Material("concrete", 0.8, 0.0),
        };

        // Sorted by Body.Id ordinal as required by WorldLoader / BvhSpatialQuery.
        var bodies = new[]
        {
            new Body("box_floor", 0, "concrete", new Shape
            {
                Kind = ShapeKind.Box,
                Center = new Vec3(0.0, -0.5, 0.0),
                Half = new Vec3(30.0, 0.5, 30.0),
                Rotation = Quat.Identity,
            }),
            new Body("door_leaf", 1, "concrete", new Shape
            {
                Kind = ShapeKind.Box,
                Center = new Vec3(5.0, 1.5, 2.0),
                Half = new Vec3(0.25, 1.5, 1.8),
                Rotation = Quat.Identity,
            }),
            new Body("stair_1", 0, "concrete", new Shape
            {
                Kind = ShapeKind.Box,
                Center = new Vec3(-5.0, 0.125, 2.5),
                Half = new Vec3(1.5, 0.125, 0.5),
                Rotation = Quat.Identity,
            }),
            new Body("stair_2", 0, "concrete", new Shape
            {
                Kind = ShapeKind.Box,
                Center = new Vec3(-5.0, 0.25, 3.5),
                Half = new Vec3(1.5, 0.25, 0.5),
                Rotation = Quat.Identity,
            }),
            new Body("stair_3", 0, "concrete", new Shape
            {
                Kind = ShapeKind.Box,
                Center = new Vec3(-5.0, 0.375, 4.5),
                Half = new Vec3(1.5, 0.375, 0.5),
                Rotation = Quat.Identity,
            }),
            new Body("stair_4", 0, "concrete", new Shape
            {
                Kind = ShapeKind.Box,
                Center = new Vec3(-5.0, 0.50, 5.5),
                Half = new Vec3(1.5, 0.50, 1.0),
                Rotation = Quat.Identity,
            }),
            new Body("wall_north", 0, "concrete", new Shape
            {
                Kind = ShapeKind.Box,
                Center = new Vec3(5.0, 1.5, -2.0),
                Half = new Vec3(0.4, 1.5, 2.0),
                Rotation = Quat.Identity,
            }),
            new Body("wall_pillar", 0, "concrete", new Shape
            {
                Kind = ShapeKind.Box,
                Center = new Vec3(-1.5, 1.5, 3.6),
                Half = new Vec3(0.45, 1.5, 0.45),
                Rotation = Quat.Identity,
            }),
            new Body("wall_south", 0, "concrete", new Shape
            {
                Kind = ShapeKind.Box,
                Center = new Vec3(5.0, 1.5, 10.0),
                Half = new Vec3(0.4, 1.5, 2.0),
                Rotation = Quat.Identity,
            }),
        };

        var world = new World(
            "dog.world",
            new Frame("y", "right", 1.0),
            new Source("hand", "blackbox-arena", "hand-v1"),
            materials,
            bodies);

        var spatial = new DeterministicSpatialQuery(new BvhSpatialQuery(world));

        // NavMesh matches blackbox-spatial doorway topology:
        // poly 0: [0,4]x[0,4] (area=1)
        // poly 1: [4,6]x[0,4] (area=2, door!)
        // poly 2: [0,4]x[4,8] (area=1)
        // poly 3: [4,10]x[4,8] (area=1)
        // poly 4: [6,10]x[0,4] (area=1)
        double[] navVerts =
        {
            0, 0, 0,
            4, 0, 0,
            4, 0, 4,
            0, 0, 4,
            6, 0, 0,
            6, 0, 4,
            10, 0, 0,
            10, 0, 4,
            4, 0, 8,
            0, 0, 8,
            10, 0, 8,
        };
        var navPolys = new[]
        {
            new NavPoly(0, new[] { 0, 1, 2, 3 }, new[] { -1, 1, 2, -1 }, 1u),
            new NavPoly(1, new[] { 1, 4, 5, 2 }, new[] { -1, 4, -1, 0 }, 2u),
            new NavPoly(2, new[] { 3, 2, 8, 9 }, new[] { 0, 3, -1, -1 }, 1u),
            new NavPoly(3, new[] { 2, 5, 7, 10, 8 }, new[] { -1, 4, -1, -1, 2 }, 1u),
            new NavPoly(4, new[] { 4, 6, 7, 5 }, new[] { -1, -1, 3, 1 }, 1u),
        };
        var navMesh = new NavMeshData("dog.nav", navVerts, navPolys, Array.Empty<OffMeshLink>());

        var tags = TagBitset.CompileTagRegistry(new[]
        {
            "Status.Debuff.Stun",
            "Skill.Melee",
            "Damage.Physical",
            "Damage.Fire",
            "Cue.Hit",
            "Cue.Reflect",
            "Cue.Burn",
            "Cue.Stun",
        });

        ulong stunExact = tags.ExactMask("Status.Debuff.Stun");
        ulong stunImplied = tags.ImpliedMask("Status.Debuff.Stun");
        ulong skillMelee = tags.ImpliedMask("Skill.Melee");
        ulong dmgPhys = tags.ImpliedMask("Damage.Physical");
        ulong dmgFire = tags.ImpliedMask("Damage.Fire");
        ulong cueHit = tags.ImpliedMask("Cue.Hit");
        ulong cueReflect = tags.ImpliedMask("Cue.Reflect");
        ulong cueBurn = tags.ImpliedMask("Cue.Burn");
        ulong cueStun = tags.ImpliedMask("Cue.Stun");

        var stageRules = new[]
        {
            new StageRule("dash_slash", "windup", "active", 3, 0, skillMelee, stunExact),
            new StageRule("dash_slash", "active", "recovery", 5, 0, skillMelee, 0UL),
            new StageRule("dash_slash", "recovery", "", 0, 0, 0UL, 0UL),
        };

        var playerMods = new[]
        {
            new Modifier("enchant_flat", "player", "attack_power", 0, ModifierOp.Add, 20.0, 10),
            new Modifier("fury_mult", "player", "attack_power", 1, ModifierOp.Mul, 1.5, 20),
        };

        var formula = new[]
        {
            FormulaOp.LoadBase(),
            FormulaOp.LoadSlot(0),
            FormulaOp.Add(),
            FormulaOp.LoadSlot(1),
            FormulaOp.Mul(),
            FormulaOp.Floor(),
        };

        var interceptors = new[]
        {
            new Interceptor("armor_e0", 10, "damage", "enemy_0", 0UL, 0UL, InterceptorOp.Scale(0.75)),
            new Interceptor("armor_e1", 10, "damage", "enemy_1", 0UL, 0UL, InterceptorOp.Scale(0.80)),
            new Interceptor("armor_e2", 10, "damage", "enemy_2", 0UL, 0UL, InterceptorOp.Scale(0.85)),
            new Interceptor("thorns_e0", 20, "damage", "enemy_0", 0UL, 0UL, InterceptorOp.Spawn("reflect", cueReflect, 0.25, true)),
        };

        return new ArenaData
        {
            World = world,
            Spatial = spatial,
            NavMesh = navMesh,
            PlayerKccConfig = new KccConfig(0.35, 1.8, 45.0, 0.35, 20.0, 5.0, 7.0),
            Tags = tags,
            StageRules = stageRules,
            PlayerModifiers = playerMods,
            AttackFormula = formula,
            CombatInterceptors = interceptors,
            StunExactMask = stunExact,
            StunImpliedMask = stunImplied,
            SkillMeleeMask = skillMelee,
            DamagePhysicalMask = dmgPhys,
            DamageFireMask = dmgFire,
            CueHitMask = cueHit,
            CueReflectMask = cueReflect,
            CueBurnMask = cueBurn,
            CueStunMask = cueStun,
            Dt = 1.0 / 60.0,
            OrcaRadius = 0.4,
            OrcaNeighborDist = 6.0,
            OrcaTimeHorizon = 1.5,
            OrcaMaxSpeed = 3.5,
            SlashRange = 3.2,
            BurnDamagePerPulse = 8.0,
        };
    }

    public static byte PlatformIndexFromId(string? id) => id switch
    {
        "box_floor" => ArenaIds.PlatformFloor,
        "stair_1" => ArenaIds.PlatformStair1,
        "stair_2" => ArenaIds.PlatformStair2,
        "stair_3" => ArenaIds.PlatformStair3,
        "stair_4" => ArenaIds.PlatformStair4,
        "wall_pillar" => ArenaIds.PlatformWallPillar,
        _ => ArenaIds.PlatformNone,
    };

    public static string PlatformIdFromIndex(byte idx) => idx switch
    {
        ArenaIds.PlatformFloor => "box_floor",
        ArenaIds.PlatformStair1 => "stair_1",
        ArenaIds.PlatformStair2 => "stair_2",
        ArenaIds.PlatformStair3 => "stair_3",
        ArenaIds.PlatformStair4 => "stair_4",
        ArenaIds.PlatformWallPillar => "wall_pillar",
        _ => "",
    };

    public static string PhaseIdStr(byte code) => code switch
    {
        ArenaIds.PhasePlayerDashSlash => "p_dash_slash",
        ArenaIds.PhasePlayerDashSlashCd => "p_dash_slash_cd",
        ArenaIds.PhasePlayerFury => "p_fury",
        ArenaIds.PhaseEnemy0Chan => "e0_chan",
        ArenaIds.PhaseEnemy0ChanAura => "e0_chan_aura",
        ArenaIds.PhaseEnemy0Burn => "burn_e0",
        ArenaIds.PhaseEnemy1Burn => "burn_e1",
        ArenaIds.PhaseEnemy2Burn => "burn_e2",
        ArenaIds.PhaseEnemy0Stun => "stun_e0",
        ArenaIds.PhaseEnemy1Stun => "stun_e1",
        ArenaIds.PhaseEnemy2Stun => "stun_e2",
        _ => "",
    };

    public static byte PhaseIdCode(string s) => s switch
    {
        "p_dash_slash" => ArenaIds.PhasePlayerDashSlash,
        "p_dash_slash_cd" => ArenaIds.PhasePlayerDashSlashCd,
        "p_fury" => ArenaIds.PhasePlayerFury,
        "e0_chan" => ArenaIds.PhaseEnemy0Chan,
        "e0_chan_aura" => ArenaIds.PhaseEnemy0ChanAura,
        "burn_e0" => ArenaIds.PhaseEnemy0Burn,
        "burn_e1" => ArenaIds.PhaseEnemy1Burn,
        "burn_e2" => ArenaIds.PhaseEnemy2Burn,
        "stun_e0" => ArenaIds.PhaseEnemy0Stun,
        "stun_e1" => ArenaIds.PhaseEnemy1Stun,
        "stun_e2" => ArenaIds.PhaseEnemy2Stun,
        _ => ArenaIds.PhaseNone,
    };

    public static string OwnerStr(byte code) => code switch
    {
        ArenaIds.OwnerPlayer => "player",
        ArenaIds.OwnerEnemy0 => "enemy_0",
        ArenaIds.OwnerEnemy1 => "enemy_1",
        ArenaIds.OwnerEnemy2 => "enemy_2",
        _ => "",
    };

    public static byte OwnerCode(string s) => s switch
    {
        "player" => ArenaIds.OwnerPlayer,
        "enemy_0" => ArenaIds.OwnerEnemy0,
        "enemy_1" => ArenaIds.OwnerEnemy1,
        "enemy_2" => ArenaIds.OwnerEnemy2,
        _ => 0,
    };

    public static string KindStr(byte code) => code switch
    {
        ArenaIds.KindDashSlash => "dash_slash",
        ArenaIds.KindCooldown => "cooldown",
        ArenaIds.KindBuff => "buff",
        ArenaIds.KindChannel => "channel",
        ArenaIds.KindChannelAura => "channel_aura",
        ArenaIds.KindBurn => "burn",
        ArenaIds.KindStun => "stun",
        _ => "",
    };

    public static byte KindCode(string s) => s switch
    {
        "dash_slash" => ArenaIds.KindDashSlash,
        "cooldown" => ArenaIds.KindCooldown,
        "buff" => ArenaIds.KindBuff,
        "channel" => ArenaIds.KindChannel,
        "channel_aura" => ArenaIds.KindChannelAura,
        "burn" => ArenaIds.KindBurn,
        "stun" => ArenaIds.KindStun,
        _ => ArenaIds.KindNone,
    };

    public static string StageStr(byte code) => code switch
    {
        ArenaIds.StageWindup => "windup",
        ArenaIds.StageActive => "active",
        ArenaIds.StageRecovery => "recovery",
        ArenaIds.StageCasting => "casting",
        ArenaIds.StageTicking => "ticking",
        ArenaIds.StageStunned => "stunned",
        _ => "",
    };

    public static byte StageCode(string s) => s switch
    {
        "windup" => ArenaIds.StageWindup,
        "active" => ArenaIds.StageActive,
        "recovery" => ArenaIds.StageRecovery,
        "casting" => ArenaIds.StageCasting,
        "ticking" => ArenaIds.StageTicking,
        "stunned" => ArenaIds.StageStunned,
        _ => ArenaIds.StageNone,
    };

    public static string ActionStr(byte code) => code switch
    {
        ArenaIds.ActionSlash => "slash",
        _ => "",
    };

    public static byte ActionCode(string s) => s switch
    {
        "slash" => ArenaIds.ActionSlash,
        _ => ArenaIds.ActionNone,
    };
}
