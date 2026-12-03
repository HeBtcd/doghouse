#pragma once

#include <algorithm>
#include <cmath>
#include "arena_types.hpp"
#include "dynamics/dynamics.hpp"

namespace dogpark
{
	struct FArenaSim : TDogLinearSim<FArenaState, FArenaCommand, FArenaData>
	{
		static constexpr int32 StepsPerSecond = 10;

		FArenaState Init(const FArenaData& Data) const
		{
			FArenaState State{};
			State.Tick = 0;
			State.HeroX = 1.5;
			State.HeroZ = 0.0;
			State.HeroVelX = 0.0;
			State.HeroVelZ = 0.0;
			State.DoorOpen = 0;
			State.DoorBlockedCount = 0;
			State.HeroHp = Data.InitHeroHp;
			State.DummyHp = Data.InitDummyHp;
			State.TotalDamageDealt = 0.0;
			State.ComboHits = 0;
			State.Phase = EComboPhase::Idle;
			State.PhaseElapsed = 0;
			State.CooldownRemaining = 0;
			State.AuraActive = 0;
			State.AuraRemaining = 0;
			State.AuraPeriodCounter = 0;
			State.ChannelActive = 0;
			State.ChannelRemaining = 0;
			State.BufAttackExpire = -1;
			State.BufChannelExpire = -1;
			State.PulseCount = 0;
			State.TransitionCount = 0;
			State.CompletedCount = 0;
			State.InterruptedCount = 0;
			State.BarrierBlockedCount = 0;
			State.CameraX = 1.5;
			State.CameraVelX = 0.0;
			State.CameraTargetX = 1.5;
			State.CameraSettled = 1;
			State.SkinTier = 0;
			State.Checksum = ComputeChecksum(State);
			return State;
		}

		void Step(FArenaState& State, TConstArrayView<FArenaCommand> Commands, const FArenaData& Data) const
		{
			const int32 CurrentTick = State.Tick;
			if (State.BufAttackExpire <= CurrentTick) State.BufAttackExpire = -1;
			if (State.BufChannelExpire <= CurrentTick) State.BufChannelExpire = -1;

			double MoveX = 0.0;
			double MoveZ = 0.0;
			for (const FArenaCommand& Cmd : Commands)
			{
				switch (Cmd.Kind)
				{
				case ECommandKind::Move:
					MoveX = Cmd.DirX;
					MoveZ = Cmd.DirZ;
					break;
				case ECommandKind::ToggleDoor:
					State.DoorOpen = State.DoorOpen == 0 ? 1 : 0;
					break;
				case ECommandKind::BufferAttack:
					State.BufAttackExpire = CurrentTick + Data.BufferWindowTicks;
					break;
				case ECommandKind::StartChannel:
					State.BufChannelExpire = CurrentTick + Data.BufferWindowTicks;
					break;
				case ECommandKind::InterruptChannel:
					if (State.ChannelActive != 0)
					{
						State.ChannelActive = 0;
						State.ChannelRemaining = 0;
						State.InterruptedCount += 1;
					}
					break;
				case ECommandKind::TriggerAura:
					State.AuraActive = 1;
					State.AuraRemaining = Data.AuraDurationTicks;
					State.AuraPeriodCounter = 0;
					break;
				case ECommandKind::SwapSkin:
					State.SkinTier = Cmd.Arg;
					break;
				}
			}

			if (State.Phase == EComboPhase::Idle && State.CooldownRemaining == 0 && State.BufAttackExpire > CurrentTick)
			{
				State.BufAttackExpire = -1;
				State.Phase = EComboPhase::Windup;
				State.PhaseElapsed = 0;
			}
			if (State.ChannelActive == 0 && State.BufChannelExpire > CurrentTick)
			{
				State.BufChannelExpire = -1;
				State.ChannelActive = 1;
				State.ChannelRemaining = Data.ChannelDurationTicks;
			}

			bool bFireComboSlash = false;
			switch (State.Phase)
			{
			case EComboPhase::Windup:
				State.PhaseElapsed += 1;
				if (State.PhaseElapsed >= Data.WindupTicks)
				{
					State.Phase = EComboPhase::Active;
					State.PhaseElapsed = 0;
					State.TransitionCount += 1;
					bFireComboSlash = true;
				}
				break;
			case EComboPhase::Active:
				State.PhaseElapsed += 1;
				if (State.PhaseElapsed >= Data.ActiveTicks)
				{
					State.Phase = EComboPhase::Recover;
					State.PhaseElapsed = 0;
					State.TransitionCount += 1;
				}
				break;
			case EComboPhase::Recover:
				State.PhaseElapsed += 1;
				if (State.PhaseElapsed >= Data.RecoverTicks)
				{
					State.Phase = EComboPhase::Idle;
					State.PhaseElapsed = 0;
					State.CompletedCount += 1;
					State.CooldownRemaining = Data.CooldownTicks;
				}
				break;
			case EComboPhase::Idle:
				if (State.CooldownRemaining > 0) State.CooldownRemaining -= 1;
				break;
			}

			bool bFireAuraPulse = false;
			if (State.AuraActive != 0)
			{
				State.AuraPeriodCounter += 1;
				if (State.AuraPeriodCounter >= Data.AuraPeriodTicks)
				{
					State.AuraPeriodCounter = 0;
					State.PulseCount += 1;
					bFireAuraPulse = true;
				}
				State.AuraRemaining -= 1;
				if (State.AuraRemaining <= 0)
				{
					State.AuraActive = 0;
					State.AuraRemaining = 0;
					State.AuraPeriodCounter = 0;
					State.CompletedCount += 1;
				}
			}

			if (State.ChannelActive != 0)
			{
				State.ChannelRemaining -= 1;
				if (State.ChannelRemaining <= 0)
				{
					State.ChannelActive = 0;
					State.ChannelRemaining = 0;
					State.CompletedCount += 1;
				}
			}

			if (bFireComboSlash)
			{
				const double SlashDmg = ComputeSlashDamage(Data);
				const double SparkDmg = ComputeSparkDamage(SlashDmg, Data);
				ApplyDamage(State, SlashDmg + SparkDmg);
				State.ComboHits += 1;
			}
			if (bFireAuraPulse)
			{
				if (State.ChannelActive != 0)
				{
					State.BarrierBlockedCount += 1;
				}
				else
				{
					const double BurnDmg = ComputeBurnDamage(Data);
					ApplyDamage(State, BurnDmg);
				}
			}

			StepArenaMovement(State, MoveX, MoveZ, Data);
			StepCameraDynamics(State, Data);

			State.Tick += 1;
			State.Checksum = ComputeChecksum(State);
		}

		FArenaState Clone(const FArenaState& State) const
		{
			return State;
		}

	private:
		static double ComputeSlashDamage(const FArenaData& Data)
		{
			const double Raw = (Data.BaseAttackPower + Data.FlatBonus) * Data.PowerScale - Data.ArmorMitigation;
			const double Scaled = Raw * 1.1 + 3.0;
			return std::clamp(Scaled, 1.0, Data.DamageCap);
		}

		static double ComputeSparkDamage(double PrimaryDamage, const FArenaData& Data)
		{
			return std::clamp(PrimaryDamage * 0.25, 1.0, Data.DamageCap);
		}

		static double ComputeBurnDamage(const FArenaData& Data)
		{
			return std::clamp(12.0 * 1.5, 1.0, Data.DamageCap);
		}

		static void ApplyDamage(FArenaState& State, double Damage)
		{
			State.TotalDamageDealt += Damage;
			const int32 Rounded = static_cast<int32>(std::round(Damage));
			State.DummyHp = std::max(0, State.DummyHp - Rounded);
		}

		static void StepArenaMovement(FArenaState& State, double MoveX, double MoveZ, const FArenaData& Data)
		{
			const double LenSq = MoveX * MoveX + MoveZ * MoveZ;
			if (LenSq > 1.0)
			{
				const double InvLen = 1.0 / std::sqrt(LenSq);
				MoveX *= InvLen;
				MoveZ *= InvLen;
			}
			double Vx = MoveX * Data.MoveSpeed;
			const double Vz = MoveZ * Data.MoveSpeed;
			double NextX = std::clamp(State.HeroX + Vx * Data.Dt, Data.ArenaMinX, Data.ArenaMaxX);
			const double NextZ = std::clamp(State.HeroZ + Vz * Data.Dt, -Data.ArenaHalfZ, Data.ArenaHalfZ);

			const bool bCrossingDoor =
				(State.HeroX <= Data.DoorX && NextX > Data.DoorX) ||
				(State.HeroX >= Data.DoorX && NextX < Data.DoorX);
			if (bCrossingDoor && (State.DoorOpen == 0 || std::abs(NextZ) > Data.DoorHalfZ))
			{
				NextX = Data.DoorX;
				Vx = 0.0;
				State.DoorBlockedCount += 1;
			}

			State.HeroX = NextX;
			State.HeroZ = NextZ;
			State.HeroVelX = Vx;
			State.HeroVelZ = Vz;
		}

		static void StepCameraDynamics(FArenaState& State, const FArenaData& Data)
		{
			const dynamics::DynamicsDef CamDef{Data.CameraFrequency, Data.CameraDamping, Data.CameraResponse};
			const dynamics::DynamicsPrecision CamPrecision{Data.CameraPrecision};
			const double PrevTarget = State.CameraTargetX;
			const double NextTarget = State.HeroX;
			const double DeltaTarget = NextTarget - PrevTarget;
			dynamics::DynamicsState CamState{State.CameraX, State.CameraVelX};
			CamState = dynamics::kick(CamState, DeltaTarget, CamDef);
			const double InputVelX = Data.Dt > 0.0 ? DeltaTarget / Data.Dt : 0.0;
			const dynamics::DynamicsState CamInput{NextTarget, InputVelX};
			CamState = dynamics::step(CamInput, CamState, CamDef, Data.Dt);
			const auto Snapped = dynamics::try_stop(CamState, NextTarget, CamDef, CamPrecision);
			State.CameraX = Snapped.state.value;
			State.CameraVelX = Snapped.state.velocity;
			State.CameraTargetX = NextTarget;
			State.CameraSettled = Snapped.stopped ? 1 : 0;
		}

		static uint32 ComputeChecksum(const FArenaState& S)
		{
			auto Q = [](double V) -> int64 { return static_cast<int64>(std::llround(V * 1000000.0)); };
			const int64 Vals[] = {
				S.Tick, Q(S.HeroX), Q(S.HeroZ), Q(S.HeroVelX), Q(S.HeroVelZ),
				S.DoorOpen, S.DoorBlockedCount, S.HeroHp, S.DummyHp,
				Q(S.TotalDamageDealt), S.ComboHits, static_cast<int64>(S.Phase), S.PhaseElapsed, S.CooldownRemaining,
				S.AuraActive, S.ChannelActive, S.PulseCount, S.TransitionCount,
				S.CompletedCount, S.InterruptedCount, S.BarrierBlockedCount,
				Q(S.CameraX), S.CameraSettled, S.SkinTier
			};
			uint32 H = 2166136261u;
			for (int64 V : Vals)
			{
				const uint64_t U = static_cast<uint64_t>(V);
				H ^= static_cast<uint32>(U & 0xffffffffull);
				H *= 16777619u;
				H ^= static_cast<uint32>(U >> 32);
				H *= 16777619u;
			}
			return H;
		}
	};
}
