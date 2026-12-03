#pragma once

#include <cstdint>
#include "DogSim.h"

namespace dogpark
{
	enum class ECommandKind : int32
	{
		Move = 0,
		ToggleDoor = 1,
		BufferAttack = 2,
		StartChannel = 3,
		InterruptChannel = 4,
		TriggerAura = 5,
		SwapSkin = 6
	};

	enum class EComboPhase : int32
	{
		Idle = 0,
		Windup = 1,
		Active = 2,
		Recover = 3
	};

	enum class ESlotKey : int32
	{
		Hero = 0,
		DoorGate = 1,
		AuraFx = 2,
		ChannelFx = 3
	};

	enum class EAssetKind : int32
	{
		HeroV1 = 1,
		HeroV2 = 2,
		HeroV3 = 3,
		DoorClosed = 10,
		DoorOpen = 11,
		BurnAuraFx = 20,
		BarrierChannelFx = 30
	};

	struct FArenaCommand
	{
		ECommandKind Kind = ECommandKind::Move;
		double DirX = 0.0;
		double DirZ = 0.0;
		int32 Arg = 0;
	};

	struct FArenaData
	{
		int32 InitHeroHp = 120;
		int32 InitDummyHp = 300;
		double BaseAttackPower = 40.0;
		double FlatBonus = 8.0;
		double PowerScale = 1.25;
		double ArmorMitigation = 10.0;
		double DamageCap = 95.0;
		double MoveSpeed = 5.0;
		double ArenaMinX = 0.0;
		double ArenaMaxX = 9.0;
		double ArenaHalfZ = 3.0;
		double DoorX = 4.0;
		double DoorHalfZ = 1.0;
		int32 WindupTicks = 1;
		int32 ActiveTicks = 1;
		int32 RecoverTicks = 1;
		int32 CooldownTicks = 2;
		int32 BufferWindowTicks = 4;
		int32 AuraDurationTicks = 6;
		int32 AuraPeriodTicks = 2;
		int32 ChannelDurationTicks = 5;
		double CameraFrequency = 2.5;
		double CameraDamping = 1.0;
		double CameraResponse = 0.0;
		double CameraPrecision = 0.02;
		double Dt = 0.1;
	};

	struct FArenaState
	{
		int32 Tick = 0;
		double HeroX = 0.0;
		double HeroZ = 0.0;
		double HeroVelX = 0.0;
		double HeroVelZ = 0.0;
		int32 DoorOpen = 0;
		int32 DoorBlockedCount = 0;

		int32 HeroHp = 0;
		int32 DummyHp = 0;
		double TotalDamageDealt = 0.0;
		int32 ComboHits = 0;

		EComboPhase Phase = EComboPhase::Idle;
		int32 PhaseElapsed = 0;
		int32 CooldownRemaining = 0;

		int32 AuraActive = 0;
		int32 AuraRemaining = 0;
		int32 AuraPeriodCounter = 0;

		int32 ChannelActive = 0;
		int32 ChannelRemaining = 0;

		int32 BufAttackExpire = -1;
		int32 BufChannelExpire = -1;

		int32 PulseCount = 0;
		int32 TransitionCount = 0;
		int32 CompletedCount = 0;
		int32 InterruptedCount = 0;
		int32 BarrierBlockedCount = 0;

		double CameraX = 0.0;
		double CameraVelX = 0.0;
		double CameraTargetX = 0.0;
		int32 CameraSettled = 0;

		int32 SkinTier = 0;
		uint32 Checksum = 0;

		bool operator==(const FArenaState&) const = default;
	};
}
