#pragma once

#include <cstring>
#include <type_traits>
#include "CoreMinimal.h"
#include "Templates/SharedPointer.h"
#include "UObject/Class.h"

struct FDogUnit
{
	bool operator==(const FDogUnit&) const
	{
		return true;
	}
};

template <typename FState, typename FCommand, typename FData = FDogUnit>
struct TDogLinearSim
{
	using FDogState = FState;
	using FDogCommand = FCommand;
	using FDogData = FData;

	static FState Init(const FData&)
	{
		return FState();
	}

	static FState Clone(const FState& State)
	{
		return FState(State);
	}
};

template <typename TSim>
struct TDogSimTraits
{
	using FState = typename TSim::FDogState;
	using FCommand = typename TSim::FDogCommand;
	using FData = typename TSim::FDogData;

	static FState Init(const TSim& Sim, const FData& Data)
	{
		if constexpr (requires { Sim.Init(Data); })
		{
			return FState(Sim.Init(Data));
		}
		else
		{
			return FState(Sim.Init());
		}
	}

	static void Step(const TSim& Sim, FState& State, TConstArrayView<FCommand> Commands, const FData& Data)
	{
		if constexpr (requires { Sim.Step(State, Commands, Data); })
		{
			static_assert(std::is_void_v<decltype(Sim.Step(State, Commands, Data))>, "TDogLinearSim::Step must mutate FState& in-place and return void");
			Sim.Step(State, Commands, Data);
		}
		else
		{
			static_assert(std::is_void_v<decltype(Sim.Step(State, Commands))>, "TDogLinearSim::Step must mutate FState& in-place and return void");
			Sim.Step(State, Commands);
		}
	}

	static FState Clone(const TSim& Sim, const FState& State)
	{
		if constexpr (requires { Sim.Clone(State); })
		{
			return FState(Sim.Clone(State));
		}
		else
		{
			return FState(State);
		}
	}
};

template <typename FMemory, typename FInput, typename FOutput>
struct TDogLayer
{
	using FDogMemory = FMemory;
	using FDogInput = FInput;
	using FDogOutput = FOutput;

	static FMemory Init()
	{
		return FMemory();
	}
};

template <typename T>
class TDogRingWindow
{
public:
	explicit TDogRingWindow(int32 InCapacity)
	{
		check(InCapacity > 0);
		Buffer.SetNum(InCapacity);
	}

	int32 Capacity() const
	{
		return Buffer.Num();
	}

	int32 Num() const
	{
		return Count;
	}

	bool IsEmpty() const
	{
		return Count == 0;
	}

	bool IsFull() const
	{
		return Count == Buffer.Num();
	}

	void Push(const T& Item)
	{
		Buffer[Head] = Item;
		Head = (Head + 1) % Buffer.Num();
		if (Count < Buffer.Num())
		{
			++Count;
		}
	}

	void Push(T&& Item)
	{
		Buffer[Head] = MoveTemp(Item);
		Head = (Head + 1) % Buffer.Num();
		if (Count < Buffer.Num())
		{
			++Count;
		}
	}

	void Clear()
	{
		for (T& Elem : Buffer)
		{
			Elem = T();
		}
		Head = 0;
		Count = 0;
	}

	const T& operator[](int32 Index) const
	{
		check(Index >= 0 && Index < Count);
		const int32 Start = Count < Buffer.Num() ? 0 : Head;
		return Buffer[(Start + Index) % Buffer.Num()];
	}

	const T& Latest() const
	{
		check(Count > 0);
		return (*this)[Count - 1];
	}

	const T& Oldest() const
	{
		check(Count > 0);
		return (*this)[0];
	}

	bool operator==(const TDogRingWindow& Other) const
	{
		if (Capacity() != Other.Capacity() || Count != Other.Count)
		{
			return false;
		}
		for (int32 Index = 0; Index < Count; ++Index)
		{
			if (!((*this)[Index] == Other[Index]))
			{
				return false;
			}
		}
		return true;
	}

private:
	TArray<T> Buffer;
	int32 Head = 0;
	int32 Count = 0;
};

template <typename TLayer>
class TDogLayerWindow
{
public:
	using FMemory = typename TLayer::FDogMemory;
	using FInput = typename TLayer::FDogInput;
	using FOutput = typename TLayer::FDogOutput;

	explicit TDogLayerWindow(int32 InCapacity, const TLayer& InLayer = TLayer())
		: Layer(InLayer)
		, Inputs(InCapacity)
	{
	}

	void Push(const FInput& Input)
	{
		Inputs.Push(Input);
	}

	void Clear()
	{
		Inputs.Clear();
	}

	const TDogRingWindow<FInput>& GetInputs() const
	{
		return Inputs;
	}

	FOutput Eval() const
	{
		FMemory Memory = Layer.Init();
		for (int32 Index = 0; Index < Inputs.Num(); ++Index)
		{
			Memory = Layer.Step(Memory, Inputs[Index]);
		}
		return Layer.Out(Memory);
	}

private:
	TLayer Layer;
	TDogRingWindow<FInput> Inputs;
};

struct FDogFlatSnapshot
{
	template <typename FState>
	static TArray<uint8> Write(const FState& State)
	{
		static_assert(std::is_trivially_copyable_v<FState>, "FDogFlatSnapshot::Write requires trivially copyable FState");
		TArray<uint8> Bytes;
		Bytes.SetNumUninitialized(sizeof(FState));
		std::memcpy(Bytes.GetData(), &State, sizeof(FState));
		return Bytes;
	}

	template <typename FState>
	static FState Read(TConstArrayView<uint8> Bytes)
	{
		static_assert(std::is_trivially_copyable_v<FState>, "FDogFlatSnapshot::Read requires trivially copyable FState");
		check(Bytes.Num() == sizeof(FState));
		FState Out{};
		std::memcpy(&Out, Bytes.GetData(), sizeof(FState));
		return Out;
	}
};

template <typename FCommand>
class TDogLog
{
	static constexpr int32 ChunkShift = 6;
	static constexpr int32 ChunkSize = 1 << ChunkShift;
	static constexpr int32 ChunkMask = ChunkSize - 1;

	struct FChunk
	{
		TArray<TArray<FCommand>> Ticks;
	};

	TDogLog(TArray<TSharedPtr<const FChunk>> InChunks, TArray<TArray<FCommand>> InTail, int32 InCount)
		: Chunks(MoveTemp(InChunks))
		, Tail(MoveTemp(InTail))
		, TotalCount(InCount)
	{
	}

	TArray<TSharedPtr<const FChunk>> Chunks;
	TArray<TArray<FCommand>> Tail;
	int32 TotalCount = 0;

public:
	TDogLog() = default;

	int32 Num() const
	{
		return TotalCount;
	}

	TDogLog Append(TConstArrayView<FCommand> Commands) const
	{
		TArray<TArray<FCommand>> NextTail = Tail;
		NextTail.Add(TArray<FCommand>(Commands));
		if (NextTail.Num() < ChunkSize)
		{
			return TDogLog(Chunks, MoveTemp(NextTail), TotalCount + 1);
		}
		TArray<TSharedPtr<const FChunk>> NextChunks = Chunks;
		NextChunks.Add(MakeShared<FChunk>(FChunk{ MoveTemp(NextTail) }));
		return TDogLog(MoveTemp(NextChunks), TArray<TArray<FCommand>>(), TotalCount + 1);
	}

	TDogLog Prefix(int32 Ticks) const
	{
		check(Ticks >= 0 && Ticks <= TotalCount);
		if (Ticks == TotalCount)
		{
			return *this;
		}
		if (Ticks == 0)
		{
			return TDogLog();
		}
		const int32 FullChunks = Ticks >> ChunkShift;
		const int32 Rem = Ticks & ChunkMask;
		TArray<TSharedPtr<const FChunk>> NextChunks;
		NextChunks.Reserve(FullChunks);
		for (int32 I = 0; I < FullChunks; ++I)
		{
			NextChunks.Add(Chunks[I]);
		}
		TArray<TArray<FCommand>> NextTail;
		if (Rem > 0)
		{
			const TArray<TArray<FCommand>>& Src = FullChunks < Chunks.Num() ? Chunks[FullChunks]->Ticks : Tail;
			NextTail.Reserve(Rem);
			for (int32 I = 0; I < Rem; ++I)
			{
				NextTail.Add(Src[I]);
			}
		}
		return TDogLog(MoveTemp(NextChunks), MoveTemp(NextTail), Ticks);
	}

	TConstArrayView<FCommand> At(int32 Tick) const
	{
		if (Tick < 0 || Tick >= TotalCount)
		{
			return TConstArrayView<FCommand>();
		}
		const int32 FullCount = Chunks.Num() << ChunkShift;
		if (Tick < FullCount)
		{
			return TConstArrayView<FCommand>(Chunks[Tick >> ChunkShift]->Ticks[Tick & ChunkMask]);
		}
		return TConstArrayView<FCommand>(Tail[Tick - FullCount]);
	}

	template <typename FFn>
	void ForEachTick(int32 Count, FFn&& Fn) const
	{
		check(Count >= 0 && Count <= TotalCount);
		int32 Remaining = Count;
		for (int32 C = 0; C < Chunks.Num() && Remaining > 0; ++C)
		{
			const TArray<TArray<FCommand>>& ChunkTicks = Chunks[C]->Ticks;
			const int32 Take = Remaining < ChunkTicks.Num() ? Remaining : ChunkTicks.Num();
			for (int32 I = 0; I < Take; ++I)
			{
				Fn(TConstArrayView<FCommand>(ChunkTicks[I]));
			}
			Remaining -= Take;
		}
		for (int32 I = 0; I < Remaining; ++I)
		{
			Fn(TConstArrayView<FCommand>(Tail[I]));
		}
	}

	template <typename FValue, typename FFold>
	FValue Fold(FValue Value, FFold&& Step) const
	{
		ForEachTick(TotalCount, [&Value, &Step](TConstArrayView<FCommand> Commands)
		{
			Value = Step(Value, Commands);
		});
		return Value;
	}
};

template <typename FState, typename FCommand>
class TDogCheckpointLog
{
	struct FEntry
	{
		int32 Tick = 0;
		FState State{};
	};

public:
	static constexpr int32 DefaultStride = 64;

	explicit TDogCheckpointLog(int32 InStride = DefaultStride)
		: Stride(InStride)
	{
		check(Stride > 0);
	}

	int32 GetStride() const
	{
		return Stride;
	}

	int32 Num() const
	{
		return Log.Num();
	}

	int32 GetCheckpointCount() const
	{
		return Checkpoints.Num();
	}

	const TDogLog<FCommand>& GetLog() const
	{
		return Log;
	}

	void Reset()
	{
		Log = TDogLog<FCommand>();
		Checkpoints.SetNum(0);
	}

	void Reset(const FState& InitialState)
	{
		Log = TDogLog<FCommand>();
		Checkpoints.SetNum(0);
		Checkpoints.Add(FEntry{ 0, InitialState });
	}

	template <typename TSim>
	void Reset(const TSim& Sim, const FState& InitialState)
	{
		Reset(TDogSimTraits<TSim>::Clone(Sim, InitialState));
	}

	void Append(TConstArrayView<FCommand> Commands, const FState& StateAfterStep)
	{
		Log = Log.Append(Commands);
		if ((Log.Num() % Stride) == 0)
		{
			SetCheckpoint(Log.Num(), StateAfterStep);
		}
	}

	template <typename TSim>
	void Step(const TSim& Sim, FState& State, TConstArrayView<FCommand> Commands, const typename TDogSimTraits<TSim>::FData& Data)
	{
		using FTraits = TDogSimTraits<TSim>;
		if (Log.Num() == 0 && (Checkpoints.Num() == 0 || Checkpoints[0].Tick != 0))
		{
			SetCheckpoint(0, FTraits::Clone(Sim, State));
		}
		Log = Log.Append(Commands);
		FTraits::Step(Sim, State, Commands, Data);
		if ((Log.Num() % Stride) == 0)
		{
			SetCheckpoint(Log.Num(), FTraits::Clone(Sim, State));
		}
	}

	template <typename TSim>
	void Step(const TSim& Sim, FState& State, TConstArrayView<FCommand> Commands)
		requires (std::is_same_v<typename TDogSimTraits<TSim>::FData, FDogUnit>)
	{
		const FDogUnit Unit{};
		Step(Sim, State, Commands, Unit);
	}

	void Truncate(int32 Tick)
	{
		check(Tick >= 0 && Tick <= Log.Num());
		Log = Log.Prefix(Tick);
		int32 Keep = Checkpoints.Num();
		while (Keep > 0 && Checkpoints[Keep - 1].Tick > Tick)
		{
			--Keep;
		}
		Checkpoints.SetNum(Keep);
	}

	void Rewind(int32 Tick)
	{
		Truncate(Tick);
	}

	bool TryGetNearestCheckpoint(int32 Tick, int32& OutTick, FState& OutState) const
	{
		check(Tick >= 0 && Tick <= Log.Num());
		int32 Lo = 0;
		int32 Hi = Checkpoints.Num() - 1;
		int32 Best = -1;
		while (Lo <= Hi)
		{
			const int32 Mid = Lo + ((Hi - Lo) >> 1);
			if (Checkpoints[Mid].Tick <= Tick)
			{
				Best = Mid;
				Lo = Mid + 1;
			}
			else
			{
				Hi = Mid - 1;
			}
		}
		if (Best >= 0)
		{
			OutTick = Checkpoints[Best].Tick;
			OutState = Checkpoints[Best].State;
			return true;
		}
		OutTick = 0;
		return false;
	}

	template <typename TSim>
	FState Seek(const TSim& Sim, const typename TDogSimTraits<TSim>::FData& Data, int32 Tick, int32& OutStepsExecuted) const
	{
		check(Tick >= 0 && Tick <= Log.Num());
		using FTraits = TDogSimTraits<TSim>;
		FState State{};
		int32 StartTick = 0;
		int32 CpTick = 0;
		if (TryGetNearestCheckpoint(Tick, CpTick, State))
		{
			State = FTraits::Clone(Sim, State);
			StartTick = CpTick;
		}
		else
		{
			State = FTraits::Init(Sim, Data);
			StartTick = 0;
		}
		OutStepsExecuted = Tick - StartTick;
		for (int32 I = StartTick; I < Tick; ++I)
		{
			FTraits::Step(Sim, State, Log.At(I), Data);
		}
		return State;
	}

	template <typename TSim>
	FState Seek(const TSim& Sim, const typename TDogSimTraits<TSim>::FData& Data, int32 Tick) const
	{
		int32 Steps = 0;
		return Seek(Sim, Data, Tick, Steps);
	}

	template <typename TSim>
	FState Seek(const TSim& Sim, int32 Tick, int32& OutStepsExecuted) const
		requires (std::is_same_v<typename TDogSimTraits<TSim>::FData, FDogUnit>)
	{
		const FDogUnit Unit{};
		return Seek(Sim, Unit, Tick, OutStepsExecuted);
	}

	template <typename TSim>
	FState Seek(const TSim& Sim, int32 Tick) const
		requires (std::is_same_v<typename TDogSimTraits<TSim>::FData, FDogUnit>)
	{
		const FDogUnit Unit{};
		int32 Steps = 0;
		return Seek(Sim, Unit, Tick, Steps);
	}

	template <typename TSim>
	FState Rebuild(const TSim& Sim, const typename TDogSimTraits<TSim>::FData& Data)
	{
		using FTraits = TDogSimTraits<TSim>;
		Checkpoints.SetNum(0);
		FState State = FTraits::Init(Sim, Data);
		Checkpoints.Add(FEntry{ 0, FTraits::Clone(Sim, State) });
		const int32 Total = Log.Num();
		for (int32 I = 0; I < Total; ++I)
		{
			FTraits::Step(Sim, State, Log.At(I), Data);
			const int32 NextTick = I + 1;
			if ((NextTick % Stride) == 0)
			{
				SetCheckpoint(NextTick, FTraits::Clone(Sim, State));
			}
		}
		return State;
	}

	template <typename TSim>
	FState Rebuild(const TSim& Sim)
		requires (std::is_same_v<typename TDogSimTraits<TSim>::FData, FDogUnit>)
	{
		const FDogUnit Unit{};
		return Rebuild(Sim, Unit);
	}

	template <typename TSim>
	void Load(const TDogLog<FCommand>& SourceLog, const TSim& Sim, const typename TDogSimTraits<TSim>::FData& Data)
	{
		Log = SourceLog;
		Rebuild(Sim, Data);
	}

private:
	void SetCheckpoint(int32 Tick, const FState& State)
	{
		if (Checkpoints.Num() > 0)
		{
			const int32 LastIdx = Checkpoints.Num() - 1;
			if (Checkpoints[LastIdx].Tick == Tick)
			{
				Checkpoints[LastIdx].State = State;
				return;
			}
			check(Tick > Checkpoints[LastIdx].Tick);
		}
		Checkpoints.Add(FEntry{ Tick, State });
	}

	int32 Stride = DefaultStride;
	TDogLog<FCommand> Log;
	TArray<FEntry> Checkpoints;
};

struct FDogSync
{
	bool bOk = true;
	int32 FirstDivergentTick = -1;
};

template <typename FState>
bool DogSame(const FState& A, const FState& B)
{
	if constexpr (requires { A == B; })
	{
		return A == B;
	}
	else if constexpr (requires { FState::StaticStruct(); })
	{
		return FState::StaticStruct()->CompareScriptStruct(&A, &B, 0);
	}
	else
	{
		static_assert(!std::is_same_v<FState, FState>, "FState must provide operator== or StaticStruct()");
		return false;
	}
}

template <typename TSim>
typename TSim::FDogState DogSeek(
	const TSim& Sim,
	const typename TDogSimTraits<TSim>::FData& Data,
	const TDogLog<typename TSim::FDogCommand>& Log,
	int32 Tick)
{
	using FTraits = TDogSimTraits<TSim>;
	using FState = typename FTraits::FState;
	using FCommand = typename FTraits::FCommand;
	FState State = FTraits::Init(Sim, Data);
	Log.ForEachTick(Tick, [&Sim, &State, &Data](TConstArrayView<FCommand> Commands)
	{
		FTraits::Step(Sim, State, Commands, Data);
	});
	return State;
}

template <typename TSim>
typename TSim::FDogState DogSeek(const TSim& Sim, const TDogLog<typename TSim::FDogCommand>& Log, int32 Tick)
	requires (std::is_same_v<typename TDogSimTraits<TSim>::FData, FDogUnit>)
{
	const FDogUnit Unit{};
	return DogSeek(Sim, Unit, Log, Tick);
}

template <typename TSim>
typename TSim::FDogState DogSeek(const TDogLog<typename TSim::FDogCommand>& Log, int32 Tick)
	requires (std::is_same_v<typename TDogSimTraits<TSim>::FData, FDogUnit>)
{
	const TSim Sim{};
	return DogSeek(Sim, Log, Tick);
}

template <typename TSim>
typename TSim::FDogState DogSeek(
	const TSim& Sim,
	const typename TDogSimTraits<TSim>::FData& Data,
	const TDogCheckpointLog<typename TDogSimTraits<TSim>::FState, typename TDogSimTraits<TSim>::FCommand>& Log,
	int32 Tick)
{
	return Log.Seek(Sim, Data, Tick);
}

template <typename TSim>
typename TSim::FDogState DogSeek(
	const TSim& Sim,
	const TDogCheckpointLog<typename TDogSimTraits<TSim>::FState, typename TDogSimTraits<TSim>::FCommand>& Log,
	int32 Tick)
	requires (std::is_same_v<typename TDogSimTraits<TSim>::FData, FDogUnit>)
{
	return Log.Seek(Sim, Tick);
}

template <typename TSim, typename FSerialize, typename FDeserialize>
FDogSync DogSynctest(
	const TSim& Sim,
	const typename TDogSimTraits<TSim>::FData& Data,
	const TDogLog<typename TSim::FDogCommand>& Log,
	FSerialize&& Serialize,
	FDeserialize&& Deserialize)
{
	using FTraits = TDogSimTraits<TSim>;
	using FState = typename FTraits::FState;
	using FCommand = typename FTraits::FCommand;

	FState First = FTraits::Init(Sim, Data);
	FState Second = FTraits::Init(Sim, Data);
	if (!DogSame(First, Second))
	{
		return FDogSync{ false, 0 };
	}

	const int32 Count = Log.Num();
	const int32 Half = Count / 2;
	FState Resumed = FTraits::Init(Sim, Data);
	bool bHasResumed = false;

	if (Half == 0)
	{
		Resumed = Deserialize(Serialize(First));
		bHasResumed = true;
		if (!DogSame(First, Resumed))
		{
			return FDogSync{ false, 0 };
		}
	}

	int32 Tick = 0;
	FDogSync Result{ true, -1 };
	Log.ForEachTick(Count, [&](TConstArrayView<FCommand> Commands)
	{
		if (!Result.bOk)
		{
			return;
		}
		FTraits::Step(Sim, First, Commands, Data);
		FTraits::Step(Sim, Second, Commands, Data);
		if (bHasResumed)
		{
			FTraits::Step(Sim, Resumed, Commands, Data);
		}
		++Tick;
		if (!DogSame(First, Second) || (bHasResumed && !DogSame(First, Resumed)))
		{
			Result = FDogSync{ false, Tick };
			return;
		}
		if (Tick == Half)
		{
			Resumed = Deserialize(Serialize(First));
			bHasResumed = true;
			if (!DogSame(First, Resumed))
			{
				Result = FDogSync{ false, Tick };
			}
		}
	});
	return Result;
}

template <typename TSim, typename FSerialize, typename FDeserialize>
FDogSync DogSynctest(
	const TSim& Sim,
	const typename TDogSimTraits<TSim>::FData& Data,
	const TDogLog<typename TSim::FDogCommand>& Log,
	FSerialize&& Serialize,
	FDeserialize&& Deserialize,
	int32 Stride)
{
	check(Stride > 0);
	using FTraits = TDogSimTraits<TSim>;
	using FState = typename FTraits::FState;
	using FCommand = typename FTraits::FCommand;

	FState First = FTraits::Init(Sim, Data);
	FState Second = FTraits::Init(Sim, Data);
	if (!DogSame(First, Second))
	{
		return FDogSync{ false, 0 };
	}

	FState Resumed = Deserialize(Serialize(First));
	if (!DogSame(First, Resumed))
	{
		return FDogSync{ false, 0 };
	}

	const int32 Count = Log.Num();
	int32 Tick = 0;
	FDogSync Result{ true, -1 };
	Log.ForEachTick(Count, [&](TConstArrayView<FCommand> Commands)
	{
		if (!Result.bOk)
		{
			return;
		}
		FTraits::Step(Sim, First, Commands, Data);
		FTraits::Step(Sim, Second, Commands, Data);
		FTraits::Step(Sim, Resumed, Commands, Data);
		++Tick;
		if (!DogSame(First, Second) || !DogSame(First, Resumed))
		{
			Result = FDogSync{ false, Tick };
			return;
		}
		if (Tick < Count && (Tick % Stride) == 0)
		{
			Resumed = Deserialize(Serialize(First));
			if (!DogSame(First, Resumed))
			{
				Result = FDogSync{ false, Tick };
			}
		}
	});
	return Result;
}

template <typename TSim>
FDogSync DogSynctest(
	const TSim& Sim,
	const typename TDogSimTraits<TSim>::FData& Data,
	const TDogLog<typename TSim::FDogCommand>& Log)
{
	using FTraits = TDogSimTraits<TSim>;
	using FState = typename FTraits::FState;
	if constexpr (std::is_trivially_copyable_v<FState>)
	{
		return DogSynctest(
			Sim,
			Data,
			Log,
			[](const FState& State) { return FDogFlatSnapshot::Write(State); },
			[](const TArray<uint8>& Bytes) { return FDogFlatSnapshot::Read<FState>(Bytes); });
	}
	else
	{
		return DogSynctest(
			Sim,
			Data,
			Log,
			[&Sim](const FState& State) { return FTraits::Clone(Sim, State); },
			[](const FState& State) { return State; });
	}
}

template <typename TSim>
FDogSync DogSynctest(
	const TSim& Sim,
	const typename TDogSimTraits<TSim>::FData& Data,
	const TDogLog<typename TSim::FDogCommand>& Log,
	int32 Stride)
{
	using FTraits = TDogSimTraits<TSim>;
	using FState = typename FTraits::FState;
	if constexpr (std::is_trivially_copyable_v<FState>)
	{
		return DogSynctest(
			Sim,
			Data,
			Log,
			[](const FState& State) { return FDogFlatSnapshot::Write(State); },
			[](const TArray<uint8>& Bytes) { return FDogFlatSnapshot::Read<FState>(Bytes); },
			Stride);
	}
	else
	{
		return DogSynctest(
			Sim,
			Data,
			Log,
			[&Sim](const FState& State) { return FTraits::Clone(Sim, State); },
			[](const FState& State) { return State; },
			Stride);
	}
}

template <typename TSim, typename FSerialize, typename FDeserialize>
FDogSync DogSynctest(
	const TSim& Sim,
	const TDogLog<typename TSim::FDogCommand>& Log,
	FSerialize&& Serialize,
	FDeserialize&& Deserialize)
	requires (std::is_same_v<typename TDogSimTraits<TSim>::FData, FDogUnit>)
{
	const FDogUnit Unit{};
	return DogSynctest(Sim, Unit, Log, Serialize, Deserialize);
}

template <typename TSim>
FDogSync DogSynctest(const TSim& Sim, const TDogLog<typename TSim::FDogCommand>& Log)
	requires (std::is_same_v<typename TDogSimTraits<TSim>::FData, FDogUnit>)
{
	const FDogUnit Unit{};
	return DogSynctest(Sim, Unit, Log);
}

template <typename TSim>
FDogSync DogSynctest(const TDogLog<typename TSim::FDogCommand>& Log)
	requires (std::is_same_v<typename TDogSimTraits<TSim>::FData, FDogUnit>)
{
	const TSim Sim{};
	return DogSynctest(Sim, Log);
}

template <typename TLayer>
typename TLayer::FDogOutput DogView(const TLayer& Layer, const TDogRingWindow<typename TLayer::FDogInput>& Window)
{
	typename TLayer::FDogMemory Memory = Layer.Init();
	for (int32 Index = 0; Index < Window.Num(); ++Index)
	{
		Memory = Layer.Step(Memory, Window[Index]);
	}
	return Layer.Out(Memory);
}
