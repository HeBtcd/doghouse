#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#include <map>
#include "CoreMinimal.h"
#include "DogSim.h"
#include "DogReconcile.h"

struct FDemoState
{
	int32 Tick = 0;
	int32 X = 0;
	int32 Hp = 100;
};

struct FDemoSim : TDogLinearSim<FDemoState, int32, int32>
{
	FDemoState Init(const int32& Data) const { return FDemoState{0, 0, Data}; }
	void Step(FDemoState& State, TConstArrayView<int32> Commands, const int32&) const
	{
		int32 Dx = 0;
		for (const int32 X : Commands) Dx += X;
		State = FDemoState{State.Tick + 1, State.X + Dx, State.Tick % 5 == 0 ? State.Hp - 1 : State.Hp};
	}
	FDemoState Clone(const FDemoState& State) const { return State; }
};

static TArray<int32> Batch(int32 T)
{
	TArray<int32> Out;
	if ((T % 3) != 0)
	{
		Out.Add(T);
		Out.Add((T % 7) - 3);
	}
	return Out;
}

static std::string StateJson(const FDemoState& S)
{
	std::ostringstream O;
	O << "{\"tick\":" << S.Tick << ",\"x\":" << S.X << ",\"hp\":" << S.Hp << "}";
	return O.str();
}

struct FFx
{
	std::string Kind;
	int32 Handle = 0;
	std::string Asset;
	int32 Instance = 0;
};

static std::string EffectJson(const FFx& F)
{
	std::ostringstream O;
	if (F.Kind == "cancelLoad") O << "{\"kind\":\"cancelLoad\",\"handle\":" << F.Handle << "}";
	else O << "{\"kind\":\"returnToPool\",\"" << "asset\":\"" << F.Asset << "\",\"instance\":" << F.Instance << "}";
	return O.str();
}

using FRec = TDogReconciler<std::string, std::string, int32, int32>;
using FSlot = TDogReconcileSlot<std::string, std::string, int32, int32>;

static const char* StateName(EDogSlotState S)
{
	if (S == EDogSlotState::Ready) return "Ready";
	if (S == EDogSlotState::Releasing) return "Releasing";
	return "Loading";
}

static std::string SlotJson(const FSlot& S)
{
	std::ostringstream O;
	O << "{\"key\":\"" << S.Key << "\",\"asset\":\"" << S.Asset << "\",\"state\":\"" << StateName(S.State) << "\",\"handle\":" << S.Handle << ",\"instance\":" << S.Instance << "}";
	return O.str();
}

static std::string Snapshot(int32 Step, const std::string& Op, const FRec& R, const std::vector<FFx>& All, size_t Before, int32 Ok = -1)
{
	TArray<std::string> Keys;
	R.GetSlots().GetKeys(Keys);
	Keys.Sort();
	std::ostringstream O;
	O << "{\"step\":" << Step << ",\"op\":\"" << Op << "\"";
	if (Ok >= 0) O << ",\"ok\":" << (Ok != 0 ? "true" : "false");
	O << ",\"pendingLoads\":" << R.GetPendingLoads() << ",\"readyCount\":" << R.GetReadyCount() << ",\"releasingCount\":" << R.GetReleasingCount();
	O << ",\"isCaptureReady\":" << (R.IsCaptureReady() ? "true" : "false") << ",\"slotCount\":" << Keys.Num() << ",\"slots\":[";
	for (int32 I = 0; I < Keys.Num(); ++I)
	{
		if (I != 0) O << ',';
		O << SlotJson(*R.GetSlots().Find(Keys[I]));
	}
	O << "],\"effects\":[";
	for (size_t I = Before; I < All.size(); ++I)
	{
		if (I != Before) O << ',';
		O << EffectJson(All[I]);
	}
	O << "]}";
	return O.str();
}

static int32 HandleFor(const std::string& Asset)
{
	if (Asset == "HeroV1") return 101;
	if (Asset == "HeroV2") return 103;
	if (Asset == "HeroV3") return 105;
	if (Asset == "ShieldFx") return 102;
	return 104;
}

static std::string ReconcileJson()
{
	std::map<std::string, std::vector<int32>> Pool;
	std::vector<FFx> Effects;
	std::vector<std::string> Steps;
	auto PushPool = [&Pool](const std::string& Asset, int32 Inst) { Pool[Asset].insert(Pool[Asset].begin(), Inst); };
	FRec R(
		[](const std::string&, const std::string& Asset) { return HandleFor(Asset); },
		[&Effects](const int32& H) { Effects.push_back(FFx{"cancelLoad", H, "", 0}); },
		[&Effects, &PushPool](const std::string& Asset, const int32& Inst) { Effects.push_back(FFx{"returnToPool", 0, Asset, Inst}); PushPool(Asset, Inst); },
		[&Pool](const std::string& Asset, int32& Inst) {
			auto It = Pool.find(Asset);
			if (It != Pool.end() && !It->second.empty()) { Inst = It->second.front(); It->second.erase(It->second.begin()); return true; }
			return false;
		},
		true);
	auto Rec = [&Steps, &Effects](const std::string& Op, int32 Step, FRec& RR, std::initializer_list<TDogDesiredAsset<std::string, std::string>> Desired) {
		const size_t Before = Effects.size();
		RR.Reconcile(TConstArrayView<TDogDesiredAsset<std::string, std::string>>(Desired.begin(), static_cast<int32>(Desired.size())));
		Steps.push_back(Snapshot(Step, Op, RR, Effects, Before));
	};
	auto OpStep = [&Steps, &Effects, &R](int32 Step, const std::string& Op, const TFunction<bool()>& Fn) {
		const size_t Before = Effects.size();
		const bool Ok = Fn();
		Steps.push_back(Snapshot(Step, Op, R, Effects, Before, Ok ? 1 : 0));
	};
	Rec("reconcile_hero_v1", 1, R, {{"hero", "HeroV1"}});
	Rec("reconcile_add_shield", 2, R, {{"hero", "HeroV1"}, {"shield", "ShieldFx"}});
	OpStep(3, "complete_load_101", [&R]() { return R.CompleteLoad(101, 1); });
	OpStep(4, "complete_load_102", [&R]() { return R.CompleteLoad(102, 2); });
	Rec("reconcile_swap_hero_v2_add_turret", 5, R, {{"hero", "HeroV2"}, {"shield", "ShieldFx"}, {"turret", "TurretMesh"}});
	Rec("reconcile_seek_back_hero_v1", 6, R, {{"hero", "HeroV1"}});
	OpStep(7, "late_complete_cancelled_103", [&R]() { return R.CompleteLoad(103, 3); });
	OpStep(8, "late_complete_cancelled_104", [&R]() { return R.CompleteLoad(104, 4); });
	Rec("reconcile_revive_shield", 9, R, {{"hero", "HeroV1"}, {"shield", "ShieldFx"}});
	Rec("reconcile_swap_hero_v3_reuse_turret", 10, R, {{"hero", "HeroV3"}, {"turret", "TurretMesh"}});
	OpStep(11, "fail_load_105", [&R]() { return R.FailLoad(105); });
	{
		const size_t Before = Effects.size();
		const int32 Count = R.FlushReleases();
		Steps.push_back(Snapshot(12, "flush_releases_" + std::to_string(Count), R, Effects, Before));
	}
	{
		const size_t Before = Effects.size();
		R.Clear();
		Steps.push_back(Snapshot(13, "clear", R, Effects, Before));
	}
	std::vector<FFx> SyncEffects;
	std::vector<std::string> SyncStepTexts;
	FRec* SyncPtr = nullptr;
	FRec Sync(
		[&SyncPtr](const std::string& Key, const std::string&) {
			if (Key == "hero") { SyncPtr->CompleteLoad(501, 901); return 501; }
			SyncPtr->FailLoad(502); return 502;
		},
		[&SyncEffects](const int32& H) { SyncEffects.push_back(FFx{"cancelLoad", H, "", 0}); },
		[&SyncEffects](const std::string& Asset, const int32& Inst) { SyncEffects.push_back(FFx{"returnToPool", 0, Asset, Inst}); });
	SyncPtr = &Sync;
	{
		const size_t Before = SyncEffects.size();
		const TDogDesiredAsset<std::string, std::string> D[] = {{"hero", "HeroV1"}};
		Sync.Reconcile(TConstArrayView<TDogDesiredAsset<std::string, std::string>>(D, 1));
		Steps.push_back(Snapshot(14, "sync_complete_in_startLoad", Sync, SyncEffects, Before));
	}
	{
		const size_t Before = SyncEffects.size();
		const TDogDesiredAsset<std::string, std::string> D[] = {{"hero", "HeroV1"}, {"shield", "ShieldFx"}};
		Sync.Reconcile(TConstArrayView<TDogDesiredAsset<std::string, std::string>>(D, 2));
		Steps.push_back(Snapshot(15, "sync_fail_in_startLoad", Sync, SyncEffects, Before));
	}
	std::ostringstream O;
	O << '[';
	for (size_t I = 0; I < Steps.size(); ++I)
	{
		if (I != 0) O << ',';
		O << Steps[I];
	}
	O << ']';
	return O.str();
}

int main()
{
	TDogLog<int32> Log;
	for (int32 T = 0; T < 135; ++T)
	{
		const TArray<int32> B = Batch(T);
		Log = Log.Append(TConstArrayView<int32>(B.GetData(), B.Num()));
	}
	std::ostringstream Out;
	Out << "{\"logTrace\":{\"count\":" << Log.Num() << ",\"chunks\":" << (Log.Num() / 64) << ",\"tailSize\":" << (Log.Num() % 64) << ",\"probes\":[";
	const int32 ProbeTicks[] = {0, 1, 63, 64, 65, 127, 128, 129, 134, 135};
	for (int32 P = 0; P < 10; ++P)
	{
		if (P != 0) Out << ',';
		const int32 T = ProbeTicks[P];
		Out << "{\"tick\":" << T << ",\"commands\":";
		if (T < Log.Num())
		{
			Out << "[";
			const auto Cs = Log.At(T);
			for (int32 I = 0; I < Cs.Num(); ++I)
			{
				if (I != 0) Out << ',';
				Out << Cs[I];
			}
			Out << "]";
		}
		else Out << "null";
		Out << "}";
	}
	Out << "]},\"reconcilerTrace\":" << ReconcileJson();
	FDemoSim Sim;
	TDogLog<int32> FullLog;
	for (int32 T = 0; T < 200; ++T)
	{
		const TArray<int32> B = Batch(T);
		FullLog = FullLog.Append(TConstArrayView<int32>(B.GetData(), B.Num()));
	}
	FDemoState State = Sim.Init(100);
	TDogCheckpointLog<FDemoState, int32> Cp(64);
	Cp.Reset(Sim, State);
	for (int32 T = 0; T < 200; ++T)
	{
		const TArray<int32> B = Batch(T);
		Sim.Step(State, TConstArrayView<int32>(B.GetData(), B.Num()), 100);
		Cp.Append(TConstArrayView<int32>(B.GetData(), B.Num()), State);
	}
	const FDemoState Seek137 = Cp.Seek(Sim, 100, 137);
	Cp.Rewind(70);
	const FDemoState Seek70 = Cp.Seek(Sim, 100, 70);
	Out << ",\"synctestTrace\":{\"direct200\":" << StateJson(State) << ",\"seek137\":" << StateJson(Seek137) << ",\"seek70\":" << StateJson(Seek70) << "}}";
	std::cout << Out.str() << '\n';
	return 0;
}
