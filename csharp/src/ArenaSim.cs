#nullable enable
using System;
using System.Collections.Generic;
using BlackboxSpatial;
using Cadence;
using Dog.Sim;
using Ledger;

namespace BlackboxArena;

/// <summary>
/// Pure deterministic 5-library composed simulation core.
/// Zero external global writes, zero clocks, zero RNG, zero suspends.
/// </summary>
public sealed class ArenaSim : ILinearSim<ArenaState, ArenaCommand, ArenaData>
{
    public int StepsPerSecond => 60;

    public ArenaState Init(in ArenaData data)
    {
        var s = new ArenaState
        {
            Tick = 0,
            AreaMask = 1u,
            DoorUnlocked = 0,
            SwitchToggleTick = -1,
            MinEnemySeparation = 100.0,
            MaxPlayerHeight = 0.01,
            Player = new PlayerFlat
            {
                Kcc = new KccFlat
                {
                    Pos = new Vec3(-5.0, 0.01, 1.0),
                    Vel = Vec3.Zero,
                    GroundNormal = Vec3.UnitY,
                    SlopeAngle = 0.0,
                    Grounded = 1,
                    PlatformId = ArenaIds.PlatformFloor,
                },
                Facing = new Vec3(0.0, 0.0, 1.0),
                Hp = 250.0,
                MaxHp = 250.0,
                BaseAttackPower = 50.0,
                TagsMask = 0UL,
                HasFuryBuff = 1,
                HasWeaponEnchant = 1,
            },
            E0 = new EnemyFlat
            {
                Pos = new Vec3(8.0, 0.0, 1.2),
                Vel = Vec2.Zero,
                Hp = 500.0,
                ArmorScale = 0.75,
                Alive = 1,
                HasThorns = 1,
            },
            E1 = new EnemyFlat
            {
                Pos = new Vec3(8.0, 0.0, 2.0),
                Vel = Vec2.Zero,
                Hp = 500.0,
                ArmorScale = 0.80,
                Alive = 1,
                HasThorns = 0,
            },
            E2 = new EnemyFlat
            {
                Pos = new Vec3(8.0, 0.0, 2.8),
                Vel = Vec2.Zero,
                Hp = 500.0,
                ArmorScale = 0.85,
                Alive = 1,
                HasThorns = 0,
            },
        };
        return s;
    }

    public ArenaState Clone(in ArenaState state) => state;

    public void Step(ref ArenaState state, ReadOnlySpan<ArenaCommand> commands, in ArenaData data)
    {
        state.LastStepHadDashImpulse = 0;

        Vec3 moveDir = Vec3.Zero;
        bool jump = false;
        bool toggleSwitch = false;
        bool slash = false;
        bool enemyStartChan = false;
        bool enemyTryCast = false;

        for (int i = 0; i < commands.Length; i++)
        {
            var c = commands[i];
            moveDir += c.MoveDir;
            if (c.Jump) jump = true;
            if (c.ToggleSwitch) toggleSwitch = true;
            if (c.Slash) slash = true;
            if (c.EnemyStartChannel) enemyStartChan = true;
            if (c.EnemyTryCastWhileStunned) enemyTryCast = true;
        }

        // 1. Toggle switch -> flip AreaMask without re-baking NavMesh
        if (toggleSwitch && state.DoorUnlocked == 0)
        {
            state.DoorUnlocked = 1;
            state.AreaMask = 3u;
            state.SwitchToggleTick = state.Tick;
        }

        // 2. Unpack cadence phases & input buffer
        var phases = UnpackPhases(in state.Phases);
        var inputs = UnpackInputs(in state.Inputs);

        // 3. Enemy start channel cascade (parent + child)
        if (enemyStartChan && state.E0.Alive != 0)
        {
            var parent = new PhaseEntry(
                "e0_chan", "enemy_0", "", "channel", "casting",
                0, 100, 0, 0, 0UL, data.StunExactMask, 1, 1);
            var child = new PhaseEntry(
                "e0_chan_aura", "enemy_0", "e0_chan", "channel_aura", "active",
                0, 100, 0, 0, 0UL, 0UL, 1, 1);
            phases = PhaseEngine.ApplyPhase(phases, in parent, ApplyPolicy.Replace);
            phases = PhaseEngine.ApplyPhase(phases, in child, ApplyPolicy.Replace);
        }

        // 4. Push slash into cadence input buffer if requested
        if (slash)
        {
            var inp = new InputEntry("slash", state.Tick + 15);
            inputs = PhaseEngine.BufferPush(inputs, in inp);
        }

        // 5. Recompute active actor tag bitsets from active phases
        ulong pTags = CollectOwnerTags(phases, "player");
        ulong e0Tags = CollectOwnerTags(phases, "enemy_0");
        ulong e1Tags = CollectOwnerTags(phases, "enemy_1");
        ulong e2Tags = CollectOwnerTags(phases, "enemy_2");
        state.Player.TagsMask = pTags;
        state.E0.TagsMask = e0Tags;
        state.E1.TagsMask = e1Tags;
        state.E2.TagsMask = e2Tags;

        // 6. Enemy cast attempt blocked by Status.Debuff.Stun via Ledger TagBitset
        if (enemyTryCast && state.E0.Alive != 0)
        {
            bool canCast = TagBitset.MatchesTags(e0Tags, 0UL, 0UL, data.StunImpliedMask);
            if (!canCast)
            {
                state.StunBlockedCastCount += 1;
            }
        }

        // 7. Try consuming buffered slash if player is not stunned, not on cooldown, not mid-skill
        bool playerCanCast = TagBitset.MatchesTags(pTags, 0UL, 0UL, data.StunImpliedMask);
        bool onCooldown = HasPhaseId(phases, "p_dash_slash_cd");
        bool inSkill = HasPhaseId(phases, "p_dash_slash");
        if (playerCanCast && !onCooldown && !inSkill)
        {
            var consumed = PhaseEngine.BufferConsume(inputs, "slash", state.Tick);
            inputs = consumed.Inputs;
            if (consumed.Consumed)
            {
                state.BufferedSlashConsumedCount += slash ? 0 : 1;
                var skillEntry = new PhaseEntry(
                    "p_dash_slash", "player", "", "dash_slash", "windup",
                    0, 4, 0, 0, data.SkillMeleeMask, data.StunExactMask, 1, 1);
                var cdEntry = new PhaseEntry(
                    "p_dash_slash_cd", "player", "", "cooldown", "active",
                    0, 20, 0, 0, 0UL, 0UL, 1, 1);
                phases = PhaseEngine.ApplyPhase(phases, in skillEntry, ApplyPolicy.Replace);
                phases = PhaseEngine.ApplyPhase(phases, in cdEntry, ApplyPolicy.Replace);
                state.SkillWindupCount += 1;
            }
        }
        inputs = PhaseEngine.BufferPrune(inputs, state.Tick);

        // 8. Step Cadence phases
        var aliveOwners = BuildAliveOwners(in state);
        var stepRes = PhaseEngine.StepPhases(phases, data.StageRules, aliveOwners, 4);
        phases = stepRes.Entries;

        bool triggerDashSlashImpact = false;
        for (int i = 0; i < stepRes.Events.Length; i++)
        {
            var ev = stepRes.Events[i];
            if (ev.Id == "p_dash_slash" && ev.EventType == PhaseEventType.Transitioned)
            {
                if (ev.NextStage == "active")
                {
                    state.SkillActiveCount += 1;
                    triggerDashSlashImpact = true;
                }
                else if (ev.NextStage == "recovery")
                {
                    state.SkillRecoveryCount += 1;
                }
            }
            else if (ev.Kind == "burn" && ev.EventType == PhaseEventType.Pulse)
            {
                state.BurnPulseCount += 1;
                ApplyBurnPulse(ref state, ev.Owner, in data);
            }
            else if (ev.Kind == "burn" && ev.EventType == PhaseEventType.Completed)
            {
                state.BurnCompletedCount += 1;
            }
        }

        // 9. Player KCC step (with dash impulse if active triggered)
        Vec3 effectiveMove = moveDir;
        if (triggerDashSlashImpact)
        {
            effectiveMove = new Vec3(1.0, 0.0, 0.0);
            state.LastStepHadDashImpulse = 1;
        }
        if (effectiveMove.LengthSq() > 1e-9)
        {
            var hFacing = new Vec3(effectiveMove.X, 0.0, effectiveMove.Z).Normalized();
            if (hFacing.LengthSq() > 1e-9) state.Player.Facing = hFacing;
        }

        var kcc = new KccState(
            state.Player.Kcc.Pos,
            state.Player.Kcc.Vel,
            state.Player.Kcc.Grounded != 0,
            state.Player.Kcc.GroundNormal,
            state.Player.Kcc.SlopeAngle,
            ArenaWorld.PlatformIdFromIndex(state.Player.Kcc.PlatformId));

        var kccCfg = triggerDashSlashImpact
            ? data.PlayerKccConfig with { MoveSpeed = 12.0 }
            : data.PlayerKccConfig;
        var kccInp = new KccInput(effectiveMove, jump);
        Kcc.Step(ref kcc, in kccInp, in kccCfg, data.Spatial, data.Dt);

        state.Player.Kcc.Pos = kcc.Pos;
        state.Player.Kcc.Vel = kcc.Vel;
        state.Player.Kcc.Grounded = kcc.Grounded ? (byte)1 : (byte)0;
        state.Player.Kcc.GroundNormal = kcc.GroundNormal;
        state.Player.Kcc.SlopeAngle = kcc.SlopeAngle;
        state.Player.Kcc.PlatformId = ArenaWorld.PlatformIndexFromId(kcc.PlatformId);
        if (kcc.Pos.Y > state.MaxPlayerHeight)
        {
            state.MaxPlayerHeight = kcc.Pos.Y;
        }

        // 10. Resolve Dash/Slash combat hit through Ledger FormulaVM + IntentPipeline + Stun Cascade + Burn DOT
        if (triggerDashSlashImpact)
        {
            ResolveDashSlashImpact(ref state, ref phases, in data);
        }

        // 11. Enemy NavMesh A*+Funnel + ORCA crowd avoidance step
        StepEnemiesNavAndOrca(ref state, in data);

        // 12. Refresh tag masks & pack phases/inputs back into flat ArenaState
        state.Player.TagsMask = CollectOwnerTags(phases, "player");
        state.E0.TagsMask = CollectOwnerTags(phases, "enemy_0");
        state.E1.TagsMask = CollectOwnerTags(phases, "enemy_1");
        state.E2.TagsMask = CollectOwnerTags(phases, "enemy_2");
        PackPhases(phases, ref state.Phases);
        PackInputs(inputs, ref state.Inputs);
        state.Tick += 1;
    }

    private static void ApplyBurnPulse(ref ArenaState state, string owner, in ArenaData data)
    {
        var intent = new Intent("burn_pulse", "burn", "player", owner, data.BurnDamagePerPulse, data.DamageFireMask, 0);
        var res = IntentPipeline.ResolveIntents(new[] { intent }, data.CombatInterceptors, 4, 8);
        for (int i = 0; i < res.Resolved.Count; i++)
        {
            var r = res.Resolved[i];
            if (r.Target == "enemy_0") state.E0.Hp = Math.Max(0.0, state.E0.Hp - r.Amount);
            else if (r.Target == "enemy_1") state.E1.Hp = Math.Max(0.0, state.E1.Hp - r.Amount);
            else if (r.Target == "enemy_2") state.E2.Hp = Math.Max(0.0, state.E2.Hp - r.Amount);
            state.TotalBurnDamage += r.Amount;
        }
        state.IntentCueCount += res.Transitions.Count;
        state.LastTransitionHash = MixTransitionsHash(state.LastTransitionHash, res.Transitions);
    }

    private static void ResolveDashSlashImpact(ref ArenaState state, ref PhaseEntry[] phases, in ArenaData data)
    {
        var activeMods = new List<Modifier>(2);
        for (int i = 0; i < data.PlayerModifiers.Length; i++)
        {
            var m = data.PlayerModifiers[i];
            if (m.Id == "enchant_flat" && state.Player.HasWeaponEnchant == 0) continue;
            if (m.Id == "fury_mult" && state.Player.HasFuryBuff == 0) continue;
            activeMods.Add(m);
        }

        double[] slots = Modifiers.AggregateSlots(activeMods, "player", "attack_power", 2);
        double atkPower = FormulaVm.EvalFormula(state.Player.BaseAttackPower, slots, data.AttackFormula);

        var intents = new List<Intent>(3);
        var hitEnemy0 = false;
        var hitEnemy1 = false;
        var hitEnemy2 = false;

        Vec3 pPos = state.Player.Kcc.Pos;
        double rangeSq = data.SlashRange * data.SlashRange;

        if (state.E0.Alive != 0 && (state.E0.Pos - pPos).LengthSq() <= rangeSq)
        {
            hitEnemy0 = true;
            intents.Add(new Intent("slash_e0", "damage", "player", "enemy_0", atkPower, data.DamagePhysicalMask | data.DamageFireMask, 0));
        }
        if (state.E1.Alive != 0 && (state.E1.Pos - pPos).LengthSq() <= rangeSq)
        {
            hitEnemy1 = true;
            intents.Add(new Intent("slash_e1", "damage", "player", "enemy_1", atkPower, data.DamagePhysicalMask | data.DamageFireMask, 0));
        }
        if (state.E2.Alive != 0 && (state.E2.Pos - pPos).LengthSq() <= rangeSq)
        {
            hitEnemy2 = true;
            intents.Add(new Intent("slash_e2", "damage", "player", "enemy_2", atkPower, data.DamagePhysicalMask | data.DamageFireMask, 0));
        }

        if (intents.Count == 0) return;

        var res = IntentPipeline.ResolveIntents(intents, data.CombatInterceptors, 4, 16);
        for (int i = 0; i < res.Resolved.Count; i++)
        {
            var r = res.Resolved[i];
            if (r.Kind == "damage")
            {
                if (r.Target == "enemy_0") state.E0.Hp = Math.Max(0.0, state.E0.Hp - r.Amount);
                else if (r.Target == "enemy_1") state.E1.Hp = Math.Max(0.0, state.E1.Hp - r.Amount);
                else if (r.Target == "enemy_2") state.E2.Hp = Math.Max(0.0, state.E2.Hp - r.Amount);
                state.TotalDamageDealt += r.Amount;
            }
            else if (r.Kind == "reflect" && r.Target == "player")
            {
                state.Player.Hp = Math.Max(1.0, state.Player.Hp - r.Amount);
                state.TotalReflectedDamage += r.Amount;
            }
        }

        state.IntentCueCount += res.Transitions.Count;
        state.LastTransitionHash = MixTransitionsHash(state.LastTransitionHash, res.Transitions);

        if (hitEnemy0)
        {
            var intr = PhaseEngine.InterruptPhases(phases, "enemy_0", data.StunExactMask);
            phases = intr.Entries;
            for (int i = 0; i < intr.Events.Length; i++)
            {
                if (intr.Events[i].EventType == PhaseEventType.Interrupted)
                {
                    state.ChannelInterruptCascadeCount += 1;
                }
            }
            var stun0 = new PhaseEntry("stun_e0", "enemy_0", "", "stun", "stunned", 0, 30, 0, 0, data.StunImpliedMask, 0UL, 1, 1);
            var burn0 = new PhaseEntry("burn_e0", "enemy_0", "", "burn", "ticking", 0, 60, 15, 0, data.CueBurnMask, 0UL, 1, 1);
            phases = PhaseEngine.ApplyPhase(phases, in stun0, ApplyPolicy.Refresh);
            phases = PhaseEngine.ApplyPhase(phases, in burn0, ApplyPolicy.Refresh);
        }
        if (hitEnemy1)
        {
            var burn1 = new PhaseEntry("burn_e1", "enemy_1", "", "burn", "ticking", 0, 60, 15, 0, data.CueBurnMask, 0UL, 1, 1);
            phases = PhaseEngine.ApplyPhase(phases, in burn1, ApplyPolicy.Refresh);
        }
        if (hitEnemy2)
        {
            var burn2 = new PhaseEntry("burn_e2", "enemy_2", "", "burn", "ticking", 0, 60, 15, 0, data.CueBurnMask, 0UL, 1, 1);
            phases = PhaseEngine.ApplyPhase(phases, in burn2, ApplyPolicy.Refresh);
        }
    }

    private static void StepEnemiesNavAndOrca(ref ArenaState state, in ArenaData data)
    {
        var goal = new Vec3(2.8, 0.0, 2.0);
        var orcaAgents = new List<OrcaAgent>(3);

        Vec2 pref0;
        Vec2 pref1;
        Vec2 pref2;
        int polyCount0;
        int unusedPoly1;
        int unusedPoly2;
        StepEnemyNav(ref state.E0, "enemy_0", goal, state.AreaMask, in data, out pref0, out polyCount0);
        StepEnemyNav(ref state.E1, "enemy_1", goal + new Vec3(0.0, 0.0, 0.9), state.AreaMask, in data, out pref1, out unusedPoly1);
        StepEnemyNav(ref state.E2, "enemy_2", goal + new Vec3(0.0, 0.0, -0.9), state.AreaMask, in data, out pref2, out unusedPoly2);

        if (polyCount0 > 0) state.LastPathPolyCount = polyCount0;

        if (state.E0.Alive != 0) orcaAgents.Add(new OrcaAgent("enemy_0", new Vec2(state.E0.Pos.X, state.E0.Pos.Z), state.E0.Vel, pref0));
        if (state.E1.Alive != 0) orcaAgents.Add(new OrcaAgent("enemy_1", new Vec2(state.E1.Pos.X, state.E1.Pos.Z), state.E1.Vel, pref1));
        if (state.E2.Alive != 0) orcaAgents.Add(new OrcaAgent("enemy_2", new Vec2(state.E2.Pos.X, state.E2.Pos.Z), state.E2.Vel, pref2));

        var vels = Orca.StepAvoidance(orcaAgents, data.OrcaRadius, data.OrcaNeighborDist, data.OrcaTimeHorizon, data.OrcaMaxSpeed, data.Dt);
        int idx = 0;
        if (state.E0.Alive != 0)
        {
            Vec2 v = vels[idx++];
            state.E0.Vel = v;
            state.E0.Pos = new Vec3(state.E0.Pos.X + v.X * data.Dt, 0.0, state.E0.Pos.Z + v.Y * data.Dt);
        }
        if (state.E1.Alive != 0)
        {
            Vec2 v = vels[idx++];
            state.E1.Vel = v;
            state.E1.Pos = new Vec3(state.E1.Pos.X + v.X * data.Dt, 0.0, state.E1.Pos.Z + v.Y * data.Dt);
        }
        if (state.E2.Alive != 0)
        {
            Vec2 v = vels[idx++];
            state.E2.Vel = v;
            state.E2.Pos = new Vec3(state.E2.Pos.X + v.X * data.Dt, 0.0, state.E2.Pos.Z + v.Y * data.Dt);
        }

        double sep01 = (new Vec2(state.E0.Pos.X - state.E1.Pos.X, state.E0.Pos.Z - state.E1.Pos.Z)).Length();
        double sep02 = (new Vec2(state.E0.Pos.X - state.E2.Pos.X, state.E0.Pos.Z - state.E2.Pos.Z)).Length();
        double sep12 = (new Vec2(state.E1.Pos.X - state.E2.Pos.X, state.E1.Pos.Z - state.E2.Pos.Z)).Length();
        double minSep = Math.Min(sep01, Math.Min(sep02, sep12));
        if (minSep < state.MinEnemySeparation)
        {
            state.MinEnemySeparation = minSep;
        }
    }

    private static void StepEnemyNav(
        ref EnemyFlat enemy,
        string id,
        Vec3 goal,
        uint areaMask,
        in ArenaData data,
        out Vec2 prefVel,
        out int polyCount)
    {
        polyCount = 0;
        if (enemy.Alive == 0)
        {
            prefVel = Vec2.Zero;
            return;
        }

        // If stunned or channeling, hold position
        bool stunned = (enemy.TagsMask & data.StunImpliedMask) != 0UL;
        if (stunned)
        {
            prefVel = Vec2.Zero;
            return;
        }

        var path = NavMesh.FindPath(data.NavMesh, enemy.Pos, goal, areaMask);
        if (!path.Found || path.Waypoints.Length == 0)
        {
            prefVel = Vec2.Zero;
            return;
        }

        polyCount = path.PolyPath.Length;
        int wCount = Math.Min(6, path.Waypoints.Length);
        enemy.WaypointCount = wCount;
        for (int i = 0; i < wCount; i++)
        {
            enemy.Waypoints.Set(i, path.Waypoints[i]);
        }

        Vec3 targetWp = path.Waypoints[path.Waypoints.Length > 1 ? 1 : 0];
        Vec2 toTarget = new Vec2(targetWp.X - enemy.Pos.X, targetWp.Z - enemy.Pos.Z);
        double dist = toTarget.Length();
        if (dist <= 0.25)
        {
            enemy.WaypointIndex = Math.Min(wCount - 1, 1);
            prefVel = Vec2.Zero;
            return;
        }
        enemy.WaypointIndex = path.Waypoints.Length > 1 ? 1 : 0;
        prefVel = toTarget * (data.OrcaMaxSpeed / dist);
    }

    private static ulong CollectOwnerTags(PhaseEntry[] phases, string owner)
    {
        ulong mask = 0UL;
        for (int i = 0; i < phases.Length; i++)
        {
            if (phases[i].Owner == owner)
            {
                mask |= phases[i].TagsMask;
            }
        }
        return mask;
    }

    private static bool HasPhaseId(PhaseEntry[] phases, string id)
    {
        for (int i = 0; i < phases.Length; i++)
        {
            if (phases[i].Id == id) return true;
        }
        return false;
    }

    private static List<string> BuildAliveOwners(in ArenaState state)
    {
        var list = new List<string>(4) { "player" };
        if (state.E0.Alive != 0) list.Add("enemy_0");
        if (state.E1.Alive != 0) list.Add("enemy_1");
        if (state.E2.Alive != 0) list.Add("enemy_2");
        return list;
    }

    private static PhaseEntry[] UnpackPhases(in FixedPhases12 packed)
    {
        var list = new List<PhaseEntry>(12);
        for (int i = 0; i < 12; i++)
        {
            var s = packed.Get(i);
            if (s.Active == 0) continue;
            list.Add(new PhaseEntry(
                ArenaWorld.PhaseIdStr(s.IdCode),
                ArenaWorld.OwnerStr(s.OwnerCode),
                ArenaWorld.PhaseIdStr(s.ParentCode),
                ArenaWorld.KindStr(s.KindCode),
                ArenaWorld.StageStr(s.StageCode),
                s.ElapsedTicks,
                s.DurationTicks,
                s.PeriodTicks,
                s.PeriodElapsed,
                s.TagsMask,
                s.InterruptMask,
                s.Stacks,
                s.MaxStacks));
        }
        return list.ToArray();
    }

    private static void PackPhases(PhaseEntry[] entries, ref FixedPhases12 packed)
    {
        packed = default;
        int limit = Math.Min(12, entries.Length);
        for (int i = 0; i < limit; i++)
        {
            var e = entries[i];
            packed.Set(i, new PhaseSlot
            {
                Active = 1,
                IdCode = ArenaWorld.PhaseIdCode(e.Id),
                OwnerCode = ArenaWorld.OwnerCode(e.Owner),
                ParentCode = ArenaWorld.PhaseIdCode(e.ParentId),
                KindCode = ArenaWorld.KindCode(e.Kind),
                StageCode = ArenaWorld.StageCode(e.Stage),
                ElapsedTicks = e.ElapsedTicks,
                DurationTicks = e.DurationTicks,
                PeriodTicks = e.PeriodTicks,
                PeriodElapsed = e.PeriodElapsed,
                TagsMask = e.TagsMask,
                InterruptMask = e.InterruptMask,
                Stacks = e.Stacks,
                MaxStacks = e.MaxStacks,
            });
        }
    }

    private static InputEntry[] UnpackInputs(in FixedInputs4 packed)
    {
        var list = new List<InputEntry>(4);
        for (int i = 0; i < 4; i++)
        {
            var s = packed.Get(i);
            if (s.Active == 0) continue;
            list.Add(new InputEntry(ArenaWorld.ActionStr(s.ActionCode), s.ExpireTick));
        }
        return list.ToArray();
    }

    private static void PackInputs(InputEntry[] entries, ref FixedInputs4 packed)
    {
        packed = default;
        int limit = Math.Min(4, entries.Length);
        for (int i = 0; i < limit; i++)
        {
            packed.Set(i, new InputSlot
            {
                Active = 1,
                ActionCode = ArenaWorld.ActionCode(entries[i].Action),
                ExpireTick = entries[i].ExpireTick,
            });
        }
    }

    private static ulong MixTransitionsHash(ulong h, IReadOnlyList<IntentTransition> transitions)
    {
        const ulong fnvPrime = 1099511628211UL;
        if (h == 0UL) h = 14695981039346656037UL;
        for (int i = 0; i < transitions.Count; i++)
        {
            var t = transitions[i];
            h ^= (ulong)BitConverter.DoubleToInt64Bits(t.FinalAmount);
            h *= fnvPrime;
            h ^= (ulong)(t.Depth + (t.Cancelled ? 17 : 3));
            h *= fnvPrime;
        }
        return h;
    }
}
