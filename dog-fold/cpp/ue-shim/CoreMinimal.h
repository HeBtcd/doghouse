#pragma once

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

using int32 = std::int32_t;
using int64 = std::int64_t;
using uint8 = std::uint8_t;
using uint32 = std::uint32_t;
using uint64 = std::uint64_t;
using TCHAR = char;

#ifndef check
#define check(expr) assert(expr)
#endif

#ifndef TEXT
#define TEXT(x) x
#endif

#ifndef DOG_SIM_SHELL
#define DOG_SIM_SHELL
#endif

#ifndef UE_ARRAY_COUNT
#define UE_ARRAY_COUNT(arr) (static_cast<int32>(sizeof(arr) / sizeof((arr)[0])))
#endif

inline uint64 GFrameCounter = 0;

struct FColor
{
	uint8 R = 0;
	uint8 G = 0;
	uint8 B = 0;
	uint8 A = 255;

	bool operator==(const FColor&) const = default;
};

struct FMath
{
	template <typename T>
	static constexpr T Max(T A, T B) { return A > B ? A : B; }

	template <typename T>
	static constexpr T Min(T A, T B) { return A < B ? A : B; }

	template <typename T>
	static constexpr T Clamp(T Value, T MinVal, T MaxVal) { return Value < MinVal ? MinVal : (Value > MaxVal ? MaxVal : Value); }

	static int32 RoundToInt(float Value) { return static_cast<int32>(std::lround(Value)); }
};

template <typename T>
class TOptional
{
public:
	TOptional() = default;
	TOptional(const T& InVal) : Opt(InVal) {}
	TOptional(T&& InVal) : Opt(std::move(InVal)) {}

	bool IsSet() const { return Opt.has_value(); }
	T& GetValue() { return Opt.value(); }
	const T& GetValue() const { return Opt.value(); }
	void Reset() { Opt.reset(); }
	T* operator->() { return &Opt.value(); }
	const T* operator->() const { return &Opt.value(); }
	T& operator*() { return Opt.value(); }
	const T& operator*() const { return Opt.value(); }

private:
	std::optional<T> Opt;
};

struct FDelegateHandle
{
	uint64 Id = 0;
	bool IsValid() const { return Id != 0; }
	void Reset() { Id = 0; }
};

template <typename T>
inline typename std::remove_reference<T>::type&& MoveTemp(T&& Obj) noexcept
{
	return static_cast<typename std::remove_reference<T>::type&&>(Obj);
}

class FString : public std::string
{
public:
	using std::string::string;
	FString(const std::string& S) : std::string(S) {}
	FString(std::string&& S) noexcept : std::string(std::move(S)) {}
	bool IsEmpty() const { return empty(); }
};

namespace std
{
	template <>
	struct hash<FString>
	{
		size_t operator()(const FString& S) const noexcept
		{
			return std::hash<std::string>{}(S);
		}
	};
}

template <typename T>
class TConstArrayView
{
public:
	TConstArrayView() = default;
	TConstArrayView(const T* InData, int32 InNum) : DataPtr(InData), Count(InNum) {}
	template <typename Alloc>
	TConstArrayView(const std::vector<T, Alloc>& Vec) : DataPtr(Vec.data()), Count(static_cast<int32>(Vec.size())) {}

	const T* GetData() const { return DataPtr; }
	int32 Num() const { return Count; }
	const T& operator[](int32 Index) const { return DataPtr[Index]; }
	const T* begin() const { return DataPtr; }
	const T* end() const { return DataPtr + Count; }

private:
	const T* DataPtr = nullptr;
	int32 Count = 0;
};

template <int32 N>
struct TInlineAllocator
{
};

template <typename T, typename Allocator = void>
class TArray
{
public:
	TArray() = default;
	TArray(std::initializer_list<T> Init) : Vec(Init) {}
	explicit TArray(TConstArrayView<T> View) : Vec(View.begin(), View.end()) {}

	operator TConstArrayView<T>() const { return TConstArrayView<T>(Vec); }

	int32 Num() const { return static_cast<int32>(Vec.size()); }
	bool IsEmpty() const { return Vec.empty(); }
	void Reserve(int32 Cap) { Vec.reserve(static_cast<size_t>(Cap)); }
	void SetNum(int32 NewNum) { Vec.resize(static_cast<size_t>(NewNum)); }
	void SetNumUninitialized(int32 NewNum) { Vec.resize(static_cast<size_t>(NewNum)); }
	void Reset() { Vec.clear(); }
	void Empty() { Vec.clear(); }
	void Add(const T& Item) { Vec.push_back(Item); }
	void Add(T&& Item) { Vec.push_back(std::move(Item)); }
	void RemoveAt(int32 Index) { Vec.erase(Vec.begin() + static_cast<std::ptrdiff_t>(Index)); }
	T& Add_GetRef(const T& Item) { Vec.push_back(Item); return Vec.back(); }
	T& Add_GetRef(T&& Item) { Vec.push_back(std::move(Item)); return Vec.back(); }
	template <typename FPred>
	int32 RemoveAll(FPred&& Pred)
	{
		const size_t Before = Vec.size();
		Vec.erase(std::remove_if(Vec.begin(), Vec.end(), std::forward<FPred>(Pred)), Vec.end());
		return static_cast<int32>(Before - Vec.size());
	}
	template <typename FPred>
	T* FindByPredicate(FPred&& Pred)
	{
		for (T& Item : Vec)
		{
			if (Pred(Item)) return &Item;
		}
		return nullptr;
	}
	void Sort() { std::sort(Vec.begin(), Vec.end()); }
	T* GetData() { return Vec.data(); }
	const T* GetData() const { return Vec.data(); }
	T& operator[](int32 Index) { return Vec[static_cast<size_t>(Index)]; }
	const T& operator[](int32 Index) const { return Vec[static_cast<size_t>(Index)]; }
	auto begin() { return Vec.begin(); }
	auto end() { return Vec.end(); }
	auto begin() const { return Vec.begin(); }
	auto end() const { return Vec.end(); }

private:
	std::vector<T> Vec;
};

template <typename K, typename V>
class TMap
{
public:
	bool Contains(const K& Key) const { return Map.find(Key) != Map.end(); }
	V* Find(const K& Key)
	{
		auto It = Map.find(Key);
		return It == Map.end() ? nullptr : &It->second;
	}
	const V* Find(const K& Key) const
	{
		auto It = Map.find(Key);
		return It == Map.end() ? nullptr : &It->second;
	}
	V& Add(const K& Key, const V& Val) { return Map.insert_or_assign(Key, Val).first->second; }
	V& Add(const K& Key, V&& Val) { return Map.insert_or_assign(Key, std::move(Val)).first->second; }
	int32 Remove(const K& Key) { return static_cast<int32>(Map.erase(Key)); }
	void Empty() { Map.clear(); }
	V& operator[](const K& Key) { return Map.at(Key); }
	void GetKeys(TArray<K>& OutKeys) const
	{
		for (const auto& Kv : Map)
		{
			OutKeys.Add(Kv.first);
		}
	}
	auto begin() { return Map.begin(); }
	auto end() { return Map.end(); }
	auto begin() const { return Map.begin(); }
	auto end() const { return Map.end(); }

private:
	std::unordered_map<K, V> Map;
};

template <typename Sig>
using TFunction = std::function<Sig>;
