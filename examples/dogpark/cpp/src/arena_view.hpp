#pragma once

#include "DogReconcile.h"
#include "DogSim.h"
#include "arena_types.hpp"
#include "dynamics/dynamics.hpp"

namespace dogpark
{
	struct FCameraMemory
	{
		int32 Samples = 0;
		dynamics::DynamicsState FilterState{};
		double TargetX = 0.0;
		int32 SettledCount = 0;
	};

	struct FCameraView
	{
		int32 Samples = 0;
		double LatestX = 0.0;
		double LatestVelX = 0.0;
		int32 SettledCount = 0;

		bool operator==(const FCameraView&) const = default;
	};

	struct FArenaCameraLayer : TDogLayer<FCameraMemory, FArenaState, FCameraView>
	{
		dynamics::DynamicsDef Def{2.5, 1.0, 0.0};
		dynamics::DynamicsPrecision Precision{0.02};
		double Dt = 0.1;

		FArenaCameraLayer() = default;
		FArenaCameraLayer(double InFreq, double InDamp, double InResp, double InMaxError, double InDt)
			: Def{InFreq, InDamp, InResp}
			, Precision{InMaxError}
			, Dt(InDt)
		{
		}

		FCameraMemory Step(const FCameraMemory& Memory, const FArenaState& Input) const
		{
			if (Memory.Samples == 0)
			{
				return FCameraMemory{1, dynamics::DynamicsState{Input.HeroX, 0.0}, Input.HeroX, 1};
			}
			const double Delta = Input.HeroX - Memory.TargetX;
			const auto Kicked = dynamics::kick(Memory.FilterState, Delta, Def);
			const dynamics::DynamicsState TargetState{Input.HeroX, Dt > 0.0 ? Delta / Dt : 0.0};
			const auto Stepped = dynamics::step(TargetState, Kicked, Def, Dt);
			const auto Stopped = dynamics::try_stop(Stepped, Input.HeroX, Def, Precision);
			return FCameraMemory{
				Memory.Samples + 1,
				Stopped.state,
				Input.HeroX,
				Memory.SettledCount + (Stopped.stopped ? 1 : 0)
			};
		}

		FCameraView Out(const FCameraMemory& Memory) const
		{
			return FCameraView{Memory.Samples, Memory.FilterState.value, Memory.FilterState.velocity, Memory.SettledCount};
		}
	};

	inline TArray<TDogDesiredAsset<ESlotKey, EAssetKind>> DesiredForState(const FArenaState& State)
	{
		const EAssetKind HeroAsset =
			State.SkinTier == 0 ? EAssetKind::HeroV1 :
			(State.SkinTier == 1 ? EAssetKind::HeroV2 : EAssetKind::HeroV3);

		TArray<TDogDesiredAsset<ESlotKey, EAssetKind>> Out;
		Out.Add(TDogDesiredAsset<ESlotKey, EAssetKind>{ESlotKey::Hero, HeroAsset});
		Out.Add(TDogDesiredAsset<ESlotKey, EAssetKind>{ESlotKey::DoorGate, State.DoorOpen != 0 ? EAssetKind::DoorOpen : EAssetKind::DoorClosed});
		if (State.AuraActive != 0)
		{
			Out.Add(TDogDesiredAsset<ESlotKey, EAssetKind>{ESlotKey::AuraFx, EAssetKind::BurnAuraFx});
		}
		if (State.ChannelActive != 0)
		{
			Out.Add(TDogDesiredAsset<ESlotKey, EAssetKind>{ESlotKey::ChannelFx, EAssetKind::BarrierChannelFx});
		}
		return Out;
	}
}
