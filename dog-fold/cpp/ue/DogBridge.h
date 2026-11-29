#pragma once

#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <locale>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#ifdef _WIN32
#if defined(UE_BUILD_DEBUG) || defined(UE_BUILD_DEVELOPMENT) || defined(UE_BUILD_SHIPPING) || defined(UE_EDITOR)
#include "Windows/AllowWindowsPlatformTypes.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include "Windows/HideWindowsPlatformTypes.h"
#else
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifdef TEXT
#undef TEXT
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#endif
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include "CoreMinimal.h"
#include "DogSim.h"
#include "DogCapture.h"

inline std::string DogToStdString(const FString& Value)
{
#if defined(UE_BUILD_DEBUG) || defined(UE_BUILD_DEVELOPMENT) || defined(UE_BUILD_SHIPPING) || defined(UE_EDITOR)
	return std::string(TCHAR_TO_UTF8(*Value));
#else
	return std::string(Value);
#endif
}

inline FString DogFromStdString(const std::string& Value)
{
#if defined(UE_BUILD_DEBUG) || defined(UE_BUILD_DEVELOPMENT) || defined(UE_BUILD_SHIPPING) || defined(UE_EDITOR)
	return FString(UTF8_TO_TCHAR(Value.c_str()));
#else
	return FString(Value);
#endif
}

enum class EDogJsonKind : uint8
{
	Null,
	Bool,
	Number,
	String,
	Array,
	Object
};

class FDogJsonValue
{
public:
	using FArray = std::vector<FDogJsonValue>;
	using FObjectEntries = std::vector<std::pair<std::string, FDogJsonValue>>;

	FDogJsonValue() = default;

	static FDogJsonValue MakeNull()
	{
		return FDogJsonValue();
	}

	static FDogJsonValue MakeBool(bool Value)
	{
		FDogJsonValue V;
		V.Kind = EDogJsonKind::Bool;
		V.bBoolVal = Value;
		return V;
	}

	static FDogJsonValue MakeInt(int64 Value)
	{
		FDogJsonValue V;
		V.Kind = EDogJsonKind::Number;
		V.bIsInt = true;
		V.IntVal = Value;
		V.NumVal = static_cast<double>(Value);
		return V;
	}

	static FDogJsonValue MakeDouble(double Value)
	{
		FDogJsonValue V;
		V.Kind = EDogJsonKind::Number;
		V.bIsInt = false;
		V.NumVal = Value;
		return V;
	}

	static FDogJsonValue MakeString(std::string Value)
	{
		FDogJsonValue V;
		V.Kind = EDogJsonKind::String;
		V.StrVal = std::move(Value);
		return V;
	}

	static FDogJsonValue MakeArray(FArray Items = {})
	{
		FDogJsonValue V;
		V.Kind = EDogJsonKind::Array;
		V.ArrVal = std::move(Items);
		return V;
	}

	static FDogJsonValue MakeObject()
	{
		FDogJsonValue V;
		V.Kind = EDogJsonKind::Object;
		return V;
	}

	EDogJsonKind GetKind() const { return Kind; }
	bool IsNull() const { return Kind == EDogJsonKind::Null; }
	bool IsBool() const { return Kind == EDogJsonKind::Bool; }
	bool IsNumber() const { return Kind == EDogJsonKind::Number; }
	bool IsInteger() const { return Kind == EDogJsonKind::Number && bIsInt; }
	bool IsString() const { return Kind == EDogJsonKind::String; }
	bool IsArray() const { return Kind == EDogJsonKind::Array; }
	bool IsObject() const { return Kind == EDogJsonKind::Object; }

	bool AsBool() const { check(IsBool()); return bBoolVal; }
	int64 AsInt64() const
	{
		check(IsNumber());
		if (bIsInt) return IntVal;
		return static_cast<int64>(NumVal);
	}
	int32 AsInt32() const { return static_cast<int32>(AsInt64()); }
	double AsDouble() const { check(IsNumber()); return bIsInt ? static_cast<double>(IntVal) : NumVal; }
	const std::string& AsString() const { check(IsString()); return StrVal; }
	const FArray& AsArray() const { check(IsArray()); return ArrVal; }
	FArray& AsArrayMutable() { check(IsArray()); return ArrVal; }
	const FObjectEntries& AsObject() const { check(IsObject()); return ObjEntries; }

	FDogJsonValue& Add(FDogJsonValue Item)
	{
		check(IsArray());
		ArrVal.push_back(std::move(Item));
		return *this;
	}

	FDogJsonValue& Set(const std::string& Key, FDogJsonValue Value)
	{
		check(IsObject());
		auto It = ObjIndex.find(Key);
		if (It != ObjIndex.end())
		{
			ObjEntries[It->second].second = std::move(Value);
		}
		else
		{
			ObjIndex.emplace(Key, ObjEntries.size());
			ObjEntries.emplace_back(Key, std::move(Value));
		}
		return *this;
	}

	const FDogJsonValue* Find(const std::string& Key) const
	{
		if (!IsObject()) return nullptr;
		auto It = ObjIndex.find(Key);
		if (It == ObjIndex.end()) return nullptr;
		return &ObjEntries[It->second].second;
	}

	bool Contains(const std::string& Key) const
	{
		return Find(Key) != nullptr;
	}

	std::string ToJson() const
	{
		std::string Out;
		WriteTo(Out);
		return Out;
	}

	void WriteTo(std::string& Out) const
	{
		switch (Kind)
		{
		case EDogJsonKind::Null:
			Out += "null";
			break;
		case EDogJsonKind::Bool:
			Out += (bBoolVal ? "true" : "false");
			break;
		case EDogJsonKind::Number:
			if (bIsInt)
			{
				Out += std::to_string(IntVal);
			}
			else
			{
				std::ostringstream Oss;
				Oss.imbue(std::locale::classic());
				Oss << std::setprecision(17) << NumVal;
				Out += Oss.str();
			}
			break;
		case EDogJsonKind::String:
			WriteEscapedString(Out, StrVal);
			break;
		case EDogJsonKind::Array:
			Out.push_back('[');
			for (size_t I = 0; I < ArrVal.size(); ++I)
			{
				if (I > 0) Out.push_back(',');
				ArrVal[I].WriteTo(Out);
			}
			Out.push_back(']');
			break;
		case EDogJsonKind::Object:
			Out.push_back('{');
			for (size_t I = 0; I < ObjEntries.size(); ++I)
			{
				if (I > 0) Out.push_back(',');
				WriteEscapedString(Out, ObjEntries[I].first);
				Out.push_back(':');
				ObjEntries[I].second.WriteTo(Out);
			}
			Out.push_back('}');
			break;
		}
	}

	static bool TryParse(const std::string& Text, FDogJsonValue& OutValue)
	{
		size_t Pos = 0;
		SkipWs(Text, Pos);
		if (!ParseValue(Text, Pos, OutValue, 0))
		{
			return false;
		}
		SkipWs(Text, Pos);
		return Pos == Text.size();
	}

private:
	static void WriteEscapedString(std::string& Out, const std::string& Value)
	{
		Out.push_back('"');
		for (unsigned char C : Value)
		{
			switch (C)
			{
			case '"': Out += "\\\""; break;
			case '\\': Out += "\\\\"; break;
			case '\b': Out += "\\b"; break;
			case '\f': Out += "\\f"; break;
			case '\n': Out += "\\n"; break;
			case '\r': Out += "\\r"; break;
			case '\t': Out += "\\t"; break;
			default:
				if (C < 0x20)
				{
					char Buf[7];
					std::snprintf(Buf, sizeof(Buf), "\\u%04x", static_cast<unsigned int>(C));
					Out += Buf;
				}
				else
				{
					Out.push_back(static_cast<char>(C));
				}
				break;
			}
		}
		Out.push_back('"');
	}

	static void SkipWs(const std::string& S, size_t& Pos)
	{
		while (Pos < S.size())
		{
			const char C = S[Pos];
			if (C == ' ' || C == '\t' || C == '\r' || C == '\n')
			{
				++Pos;
			}
			else
			{
				break;
			}
		}
	}

	static bool ParseValue(const std::string& S, size_t& Pos, FDogJsonValue& OutValue, int32 Depth)
	{
		if (Depth > 128) return false;
		SkipWs(S, Pos);
		if (Pos >= S.size()) return false;
		const char C = S[Pos];
		if (C == '{') return ParseObject(S, Pos, OutValue, Depth + 1);
		if (C == '[') return ParseArray(S, Pos, OutValue, Depth + 1);
		if (C == '"')
		{
			std::string Str;
			if (!ParseString(S, Pos, Str)) return false;
			OutValue = MakeString(std::move(Str));
			return true;
		}
		if (C == 't' && S.compare(Pos, 4, "true") == 0)
		{
			Pos += 4;
			OutValue = MakeBool(true);
			return true;
		}
		if (C == 'f' && S.compare(Pos, 5, "false") == 0)
		{
			Pos += 5;
			OutValue = MakeBool(false);
			return true;
		}
		if (C == 'n' && S.compare(Pos, 4, "null") == 0)
		{
			Pos += 4;
			OutValue = MakeNull();
			return true;
		}
		if (C == '-' || (C >= '0' && C <= '9'))
		{
			return ParseNumber(S, Pos, OutValue);
		}
		return false;
	}

	static bool ParseObject(const std::string& S, size_t& Pos, FDogJsonValue& OutValue, int32 Depth)
	{
		OutValue = MakeObject();
		++Pos;
		SkipWs(S, Pos);
		if (Pos < S.size() && S[Pos] == '}')
		{
			++Pos;
			return true;
		}
		while (Pos < S.size())
		{
			SkipWs(S, Pos);
			if (Pos >= S.size() || S[Pos] != '"') return false;
			std::string Key;
			if (!ParseString(S, Pos, Key)) return false;
			SkipWs(S, Pos);
			if (Pos >= S.size() || S[Pos] != ':') return false;
			++Pos;
			FDogJsonValue Elem;
			if (!ParseValue(S, Pos, Elem, Depth)) return false;
			OutValue.Set(Key, std::move(Elem));
			SkipWs(S, Pos);
			if (Pos >= S.size()) return false;
			if (S[Pos] == '}')
			{
				++Pos;
				return true;
			}
			if (S[Pos] != ',') return false;
			++Pos;
		}
		return false;
	}

	static bool ParseArray(const std::string& S, size_t& Pos, FDogJsonValue& OutValue, int32 Depth)
	{
		OutValue = MakeArray();
		++Pos;
		SkipWs(S, Pos);
		if (Pos < S.size() && S[Pos] == ']')
		{
			++Pos;
			return true;
		}
		while (Pos < S.size())
		{
			FDogJsonValue Elem;
			if (!ParseValue(S, Pos, Elem, Depth)) return false;
			OutValue.Add(std::move(Elem));
			SkipWs(S, Pos);
			if (Pos >= S.size()) return false;
			if (S[Pos] == ']')
			{
				++Pos;
				return true;
			}
			if (S[Pos] != ',') return false;
			++Pos;
		}
		return false;
	}

	static bool ParseString(const std::string& S, size_t& Pos, std::string& OutStr)
	{
		if (Pos >= S.size() || S[Pos] != '"') return false;
		++Pos;
		OutStr.clear();
		while (Pos < S.size())
		{
			const unsigned char C = static_cast<unsigned char>(S[Pos++]);
			if (C == '"') return true;
			if (C < 0x20) return false;
			if (C == '\\')
			{
				if (Pos >= S.size()) return false;
				const char Esc = S[Pos++];
				switch (Esc)
				{
				case '"': OutStr.push_back('"'); break;
				case '\\': OutStr.push_back('\\'); break;
				case '/': OutStr.push_back('/'); break;
				case 'b': OutStr.push_back('\b'); break;
				case 'f': OutStr.push_back('\f'); break;
				case 'n': OutStr.push_back('\n'); break;
				case 'r': OutStr.push_back('\r'); break;
				case 't': OutStr.push_back('\t'); break;
				case 'u':
				{
					if (Pos + 4 > S.size()) return false;
					uint32 Code = 0;
					for (int32 I = 0; I < 4; ++I)
					{
						const char H = S[Pos + static_cast<size_t>(I)];
						Code <<= 4;
						if (H >= '0' && H <= '9') Code |= static_cast<uint32>(H - '0');
						else if (H >= 'a' && H <= 'f') Code |= static_cast<uint32>(10 + H - 'a');
						else if (H >= 'A' && H <= 'F') Code |= static_cast<uint32>(10 + H - 'A');
						else return false;
					}
					Pos += 4;
					if (Code < 0x80u)
					{
						OutStr.push_back(static_cast<char>(Code));
					}
					else if (Code < 0x800u)
					{
						OutStr.push_back(static_cast<char>(0xC0u | (Code >> 6)));
						OutStr.push_back(static_cast<char>(0x80u | (Code & 0x3Fu)));
					}
					else
					{
						OutStr.push_back(static_cast<char>(0xE0u | (Code >> 12)));
						OutStr.push_back(static_cast<char>(0x80u | ((Code >> 6) & 0x3Fu)));
						OutStr.push_back(static_cast<char>(0x80u | (Code & 0x3Fu)));
					}
					break;
				}
				default:
					return false;
				}
			}
			else
			{
				OutStr.push_back(static_cast<char>(C));
			}
		}
		return false;
	}

	static bool ParseNumber(const std::string& S, size_t& Pos, FDogJsonValue& OutValue)
	{
		const size_t Start = Pos;
		if (S[Pos] == '-') ++Pos;
		if (Pos >= S.size()) return false;
		if (S[Pos] == '0')
		{
			++Pos;
		}
		else if (S[Pos] >= '1' && S[Pos] <= '9')
		{
			while (Pos < S.size() && S[Pos] >= '0' && S[Pos] <= '9') ++Pos;
		}
		else
		{
			return false;
		}
		bool bFloating = false;
		if (Pos < S.size() && S[Pos] == '.')
		{
			bFloating = true;
			++Pos;
			if (Pos >= S.size() || S[Pos] < '0' || S[Pos] > '9') return false;
			while (Pos < S.size() && S[Pos] >= '0' && S[Pos] <= '9') ++Pos;
		}
		if (Pos < S.size() && (S[Pos] == 'e' || S[Pos] == 'E'))
		{
			bFloating = true;
			++Pos;
			if (Pos < S.size() && (S[Pos] == '+' || S[Pos] == '-')) ++Pos;
			if (Pos >= S.size() || S[Pos] < '0' || S[Pos] > '9') return false;
			while (Pos < S.size() && S[Pos] >= '0' && S[Pos] <= '9') ++Pos;
		}
		const std::string Slice = S.substr(Start, Pos - Start);
		if (!bFloating)
		{
			char* EndPtr = nullptr;
			const long long Val = std::strtoll(Slice.c_str(), &EndPtr, 10);
			if (EndPtr == Slice.c_str() + Slice.size())
			{
				OutValue = MakeInt(static_cast<int64>(Val));
				return true;
			}
		}
		char* EndPtr = nullptr;
		const double Val = std::strtod(Slice.c_str(), &EndPtr);
		if (EndPtr == Slice.c_str() + Slice.size() && std::isfinite(Val))
		{
			OutValue = MakeDouble(Val);
			return true;
		}
		return false;
	}

	EDogJsonKind Kind = EDogJsonKind::Null;
	bool bBoolVal = false;
	bool bIsInt = false;
	int64 IntVal = 0;
	double NumVal = 0.0;
	std::string StrVal;
	FArray ArrVal;
	FObjectEntries ObjEntries;
	std::unordered_map<std::string, size_t> ObjIndex;
};

inline std::string DogSha256Prefixed(const std::string& Input)
{
	static constexpr uint32 K[64] = {
		0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
		0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
		0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
		0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
		0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
		0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
		0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
		0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
	};
	auto Rotr = [](uint32 X, uint32 N) -> uint32 { return (X >> N) | (X << (32u - N)); };

	uint32 H[8] = {
		0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
		0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u
	};

	std::vector<uint8> Data(Input.begin(), Input.end());
	const uint64 BitLen = static_cast<uint64>(Data.size()) * 8ull;
	Data.push_back(0x80u);
	while ((Data.size() % 64u) != 56u) Data.push_back(0u);
	for (int32 Shift = 56; Shift >= 0; Shift -= 8)
	{
		Data.push_back(static_cast<uint8>((BitLen >> static_cast<uint32>(Shift)) & 0xffull));
	}

	for (size_t Offset = 0; Offset < Data.size(); Offset += 64u)
	{
		uint32 W[64]{};
		for (size_t I = 0; I < 16u; ++I)
		{
			const size_t B = Offset + I * 4u;
			W[I] = (static_cast<uint32>(Data[B]) << 24) |
				(static_cast<uint32>(Data[B + 1]) << 16) |
				(static_cast<uint32>(Data[B + 2]) << 8) |
				static_cast<uint32>(Data[B + 3]);
		}
		for (size_t I = 16; I < 64u; ++I)
		{
			const uint32 S0 = Rotr(W[I - 15], 7u) ^ Rotr(W[I - 15], 18u) ^ (W[I - 15] >> 3);
			const uint32 S1 = Rotr(W[I - 2], 17u) ^ Rotr(W[I - 2], 19u) ^ (W[I - 2] >> 10);
			W[I] = W[I - 16] + S0 + W[I - 7] + S1;
		}
		uint32 A = H[0], B = H[1], C = H[2], D = H[3], E = H[4], F = H[5], G = H[6], HH = H[7];
		for (size_t I = 0; I < 64u; ++I)
		{
			const uint32 S1 = Rotr(E, 6u) ^ Rotr(E, 11u) ^ Rotr(E, 25u);
			const uint32 Ch = (E & F) ^ ((~E) & G);
			const uint32 Temp1 = HH + S1 + Ch + K[I] + W[I];
			const uint32 S0 = Rotr(A, 2u) ^ Rotr(A, 13u) ^ Rotr(A, 22u);
			const uint32 Maj = (A & B) ^ (A & C) ^ (B & C);
			const uint32 Temp2 = S0 + Maj;
			HH = G; G = F; F = E; E = D + Temp1;
			D = C; C = B; B = A; A = Temp1 + Temp2;
		}
		H[0] += A; H[1] += B; H[2] += C; H[3] += D;
		H[4] += E; H[5] += F; H[6] += G; H[7] += HH;
	}

	static constexpr char Hex[] = "0123456789abcdef";
	std::string Out = "sha256:";
	Out.reserve(7 + 64);
	for (int32 I = 0; I < 8; ++I)
	{
		for (int32 Shift = 28; Shift >= 0; Shift -= 4)
		{
			Out.push_back(Hex[(H[I] >> static_cast<uint32>(Shift)) & 0x0fu]);
		}
	}
	return Out;
}

struct FDogAssertionResult
{
	bool bPass = false;
	std::string Message;
	bool bHasMessage = false;
	FDogJsonValue Expected;
	bool bHasExpected = false;
	FDogJsonValue Actual;
	bool bHasActual = false;
};

template <typename FState>
struct TDogAssertion
{
	std::string Id;
	std::function<FDogAssertionResult(const FState&)> Check;
};

struct FDogFrameOutput
{
	std::string ManifestPath;
	FDogFrameTelemetry Telemetry{};
};

template <typename TSim>
struct TDogGameBridgeAdapter
{
	using FTraits = TDogSimTraits<TSim>;
	using FState = typename FTraits::FState;
	using FCommand = typename FTraits::FCommand;
	using FData = typename FTraits::FData;

	std::string GameId;
	std::string GameVersion;
	int32 StepsPerSecond = 60;
	TSim Sim{};
	std::vector<FDogJsonValue> Actions;
	std::vector<TDogAssertion<FState>> Assertions;
	std::function<FData(int32, const FDogJsonValue*)> ResolveData;
	std::function<FCommand(const FDogJsonValue&)> DecodeCommand;
	std::function<FDogJsonValue(const FCommand&)> EncodeCommand;
	std::function<FDogJsonValue(const FState&)> EncodeState;
	std::function<FState(const FDogJsonValue&)> DecodeState;
	std::function<std::string(const FState&)> HashState;
	FDogCaptureFence* Fence = nullptr;
	std::function<FDogFrameOutput(const FDogCaptureRequest&, const std::string&, int32, const FState&, FDogCaptureFence&)> RenderFrame;
};

class IDogBridgeHandler
{
public:
	virtual ~IDogBridgeHandler() = default;
	virtual std::string HandleLine(const std::string& Line, bool& bOutShouldClose) = 0;
};

template <typename TSim>
class TDogBridgeSession : public IDogBridgeHandler
{
public:
	using FAdapter = TDogGameBridgeAdapter<TSim>;
	using FTraits = TDogSimTraits<TSim>;
	using FState = typename FTraits::FState;
	using FCommand = typename FTraits::FCommand;
	using FData = typename FTraits::FData;

	explicit TDogBridgeSession(FAdapter InAdapter)
		: Adapter(std::move(InAdapter))
	{
		for (const auto& A : Adapter.Assertions)
		{
			AssertionMap.emplace(A.Id, A);
		}
	}

	int32 GetTick() const { return Checkpoints.Num(); }
	bool IsLive() const { return bLive; }
	const FState& GetState() const { return State; }
	const TDogCheckpointLog<FState, FCommand>& GetCheckpoints() const { return Checkpoints; }
	FDogCaptureFence& GetFence() { return Adapter.Fence ? *Adapter.Fence : OwnedFence; }

	std::string HandleLine(const std::string& Line, bool& bOutShouldClose) override
	{
		bOutShouldClose = false;
		FDogJsonValue Req;
		if (!FDogJsonValue::TryParse(Line, Req))
		{
			return ErrorReply("usage", "line is not JSON").ToJson();
		}
		return Handle(Req, bOutShouldClose).ToJson();
	}

	FDogJsonValue Handle(const FDogJsonValue& Request, bool& bOutShouldClose)
	{
		bOutShouldClose = false;
		if (!Request.IsObject())
		{
			return ErrorReply("usage", "request must be an object");
		}
		const FDogJsonValue* OpVal = Request.Find("op");
		if (!OpVal || !OpVal->IsString())
		{
			return ErrorReply("usage", "request must include string op");
		}
		const std::string& Op = OpVal->AsString();
		if (Op == "hello") return HandleHello(Request);
		if (Op == "reset") return HandleReset(Request);
		if (Op == "step") return HandleStep(Request);
		if (Op == "run") return HandleRun(Request);
		if (Op == "seek") return HandleSeek(Request);
		if (Op == "snapshot") return HandleSnapshot(Request);
		if (Op == "restore") return HandleRestore(Request);
		if (Op == "state") return HandleState(Request);
		if (Op == "assert") return HandleAssert(Request);
		if (Op == "frame") return HandleFrame(Request);
		if (Op == "bye") return HandleBye(Request, bOutShouldClose);
		return ErrorReply("usage", "unknown op " + Op);
	}

private:
	FDogJsonValue HandleHello(const FDogJsonValue& Request)
	{
		FDogJsonValue Err;
		if (!CheckAllowedFields(Request, "hello", {}, Err)) return Err;
		FDogJsonValue Caps = FDogJsonValue::MakeArray();
		Caps.Add(FDogJsonValue::MakeString("seek"));
		Caps.Add(FDogJsonValue::MakeString("snapshot"));
		Caps.Add(FDogJsonValue::MakeString("state"));
		Caps.Add(FDogJsonValue::MakeString("assert"));
		Caps.Add(FDogJsonValue::MakeString("frame"));

		FDogJsonValue AssertionIds = FDogJsonValue::MakeArray();
		for (const auto& A : Adapter.Assertions)
		{
			AssertionIds.Add(FDogJsonValue::MakeString(A.Id));
		}
		FDogJsonValue Game = FDogJsonValue::MakeObject();
		Game.Set("id", FDogJsonValue::MakeString(Adapter.GameId));
		Game.Set("version", FDogJsonValue::MakeString(Adapter.GameVersion));

		FDogJsonValue Reply = FDogJsonValue::MakeObject();
		Reply.Set("ok", FDogJsonValue::MakeBool(true));
		Reply.Set("protocol", FDogJsonValue::MakeString("dog.game"));
		Reply.Set("game", std::move(Game));
		Reply.Set("caps", std::move(Caps));
		Reply.Set("steps_per_second", FDogJsonValue::MakeInt(Adapter.StepsPerSecond > 0 ? Adapter.StepsPerSecond : 60));
		Reply.Set("actions", FDogJsonValue::MakeArray(Adapter.Actions));
		Reply.Set("assertions", std::move(AssertionIds));
		return Reply;
	}

	FDogJsonValue HandleReset(const FDogJsonValue& Request)
	{
		FDogJsonValue Err;
		if (!CheckAllowedFields(Request, "reset", { "seed", "checkpoint_every", "data" }, Err)) return Err;
		const FDogJsonValue* SeedVal = Request.Find("seed");
		if (!SeedVal || !SeedVal->IsInteger())
		{
			return ErrorReply("usage", "reset needs integer seed");
		}
		const int64 NextSeed = SeedVal->AsInt64();
		if (NextSeed < 0 || NextSeed > 0xffffffffll)
		{
			return ErrorReply("usage", "seed must be an integer in 0..4294967295");
		}
		int32 Stride = TDogCheckpointLog<FState, FCommand>::DefaultStride;
		if (const FDogJsonValue* EveryVal = Request.Find("checkpoint_every"))
		{
			if (!EveryVal->IsInteger() || EveryVal->AsInt64() < 1)
			{
				return ErrorReply("usage", "checkpoint_every must be an integer >= 1");
			}
			Stride = static_cast<int32>(EveryVal->AsInt64());
		}
		bool bNextHasData = false;
		FDogJsonValue NextDataArg;
		if (const FDogJsonValue* RawData = Request.Find("data"); RawData && !RawData->IsNull())
		{
			if (!RawData->IsString() && !RawData->IsObject())
			{
				return ErrorReply("usage", "data must be a string or object");
			}
			bNextHasData = true;
			NextDataArg = *RawData;
		}
		FData NextData = Adapter.ResolveData(static_cast<int32>(NextSeed), bNextHasData ? &NextDataArg : nullptr);
		FState InitState = FTraits::Init(Adapter.Sim, NextData);
		Seed = NextSeed;
		bHasDataArg = bNextHasData;
		DataArg = std::move(NextDataArg);
		Data = std::move(NextData);
		State = std::move(InitState);
		Checkpoints = TDogCheckpointLog<FState, FCommand>(Stride);
		Checkpoints.Reset(Adapter.Sim, State);
		HashAt.clear();
		HashAt.push_back(ComputeHash(State));
		bLive = true;

		FDogJsonValue Reply = FDogJsonValue::MakeObject();
		Reply.Set("ok", FDogJsonValue::MakeBool(true));
		Reply.Set("tick", FDogJsonValue::MakeInt(0));
		Reply.Set("hash", FDogJsonValue::MakeString(HashAt[0]));
		return Reply;
	}

	FDogJsonValue HandleStep(const FDogJsonValue& Request)
	{
		FDogJsonValue Err;
		if (!CheckAllowedFields(Request, "step", { "commands" }, Err)) return Err;
		if (!bLive) return ErrorReply("usage", "reset first");
		const FDogJsonValue* CmdsVal = Request.Find("commands");
		if (!CmdsVal || !CmdsVal->IsArray())
		{
			return ErrorReply("usage", "step needs commands array");
		}
		TArray<FCommand> Cmds = DecodeBatch(*CmdsVal);
		Checkpoints.Step(Adapter.Sim, State, TConstArrayView<FCommand>(Cmds), Data);
		const std::string Digest = ComputeHash(State);
		HashAt.push_back(Digest);

		FDogJsonValue Reply = FDogJsonValue::MakeObject();
		Reply.Set("ok", FDogJsonValue::MakeBool(true));
		Reply.Set("tick", FDogJsonValue::MakeInt(GetTick()));
		Reply.Set("hash", FDogJsonValue::MakeString(Digest));
		return Reply;
	}

	FDogJsonValue HandleRun(const FDogJsonValue& Request)
	{
		FDogJsonValue Err;
		if (!CheckAllowedFields(Request, "run", { "ticks" }, Err)) return Err;
		if (!bLive) return ErrorReply("usage", "reset first");
		const FDogJsonValue* TicksVal = Request.Find("ticks");
		if (!TicksVal || !TicksVal->IsArray())
		{
			return ErrorReply("usage", "run needs ticks array");
		}
		FDogJsonValue Hashes = FDogJsonValue::MakeArray();
		for (const FDogJsonValue& BatchVal : TicksVal->AsArray())
		{
			if (!BatchVal.IsArray())
			{
				return ErrorReply("usage", "every tick must be a batch");
			}
			TArray<FCommand> Cmds = DecodeBatch(BatchVal);
			Checkpoints.Step(Adapter.Sim, State, TConstArrayView<FCommand>(Cmds), Data);
			const std::string Digest = ComputeHash(State);
			HashAt.push_back(Digest);
			Hashes.Add(FDogJsonValue::MakeString(Digest));
		}
		FDogJsonValue Reply = FDogJsonValue::MakeObject();
		Reply.Set("ok", FDogJsonValue::MakeBool(true));
		Reply.Set("tick", FDogJsonValue::MakeInt(GetTick()));
		Reply.Set("hashes", std::move(Hashes));
		return Reply;
	}

	FDogJsonValue HandleSeek(const FDogJsonValue& Request)
	{
		FDogJsonValue Err;
		if (!CheckAllowedFields(Request, "seek", { "tick" }, Err)) return Err;
		if (!bLive) return ErrorReply("usage", "reset first");
		const FDogJsonValue* TickVal = Request.Find("tick");
		if (!TickVal || !TickVal->IsInteger())
		{
			return ErrorReply("usage", "seek needs integer tick");
		}
		const int64 Target = TickVal->AsInt64();
		if (Target < 0 || Target > static_cast<int64>(GetTick()))
		{
			return ErrorReply("usage", "tick must be an integer in 0.." + std::to_string(GetTick()));
		}
		const int32 T = static_cast<int32>(Target);
		Checkpoints.Truncate(T);
		State = Checkpoints.Seek(Adapter.Sim, Data, T);
		if (HashAt.size() > static_cast<size_t>(T) + 1u)
		{
			HashAt.resize(static_cast<size_t>(T) + 1u);
		}
		FDogJsonValue Reply = FDogJsonValue::MakeObject();
		Reply.Set("ok", FDogJsonValue::MakeBool(true));
		Reply.Set("tick", FDogJsonValue::MakeInt(T));
		Reply.Set("hash", FDogJsonValue::MakeString(HashAt[static_cast<size_t>(T)]));
		return Reply;
	}

	FDogJsonValue HandleSnapshot(const FDogJsonValue& Request)
	{
		FDogJsonValue Err;
		if (!CheckAllowedFields(Request, "snapshot", {}, Err)) return Err;
		if (!bLive) return ErrorReply("usage", "reset first");
		FDogJsonValue LogJson = FDogJsonValue::MakeArray();
		const TDogLog<FCommand>& RawLog = Checkpoints.GetLog();
		for (int32 T = 0; T < RawLog.Num(); ++T)
		{
			FDogJsonValue BatchJson = FDogJsonValue::MakeArray();
			for (const FCommand& Cmd : RawLog.At(T))
			{
				BatchJson.Add(Adapter.EncodeCommand(Cmd));
			}
			LogJson.Add(std::move(BatchJson));
		}
		FDogJsonValue HashesJson = FDogJsonValue::MakeArray();
		for (const std::string& H : HashAt)
		{
			HashesJson.Add(FDogJsonValue::MakeString(H));
		}
		FDogJsonValue Snap = FDogJsonValue::MakeObject();
		Snap.Set("seed", FDogJsonValue::MakeInt(Seed));
		Snap.Set("stride", FDogJsonValue::MakeInt(Checkpoints.GetStride()));
		Snap.Set("log", std::move(LogJson));
		Snap.Set("hashAt", std::move(HashesJson));
		Snap.Set("state", Adapter.EncodeState(State));
		if (bHasDataArg) Snap.Set("data", DataArg);

		FDogJsonValue Reply = FDogJsonValue::MakeObject();
		Reply.Set("ok", FDogJsonValue::MakeBool(true));
		Reply.Set("tick", FDogJsonValue::MakeInt(GetTick()));
		Reply.Set("hash", FDogJsonValue::MakeString(HashAt[static_cast<size_t>(GetTick())]));
		Reply.Set("snapshot", std::move(Snap));
		return Reply;
	}

	FDogJsonValue HandleRestore(const FDogJsonValue& Request)
	{
		FDogJsonValue Err;
		if (!CheckAllowedFields(Request, "restore", { "snapshot" }, Err)) return Err;
		if (!bLive) return ErrorReply("usage", "reset first");
		const FDogJsonValue* Snap = Request.Find("snapshot");
		if (!Snap || !Snap->IsObject())
		{
			return ErrorReply("usage", "snapshot is not one this host made");
		}
		const FDogJsonValue* SeedVal = Snap->Find("seed");
		const FDogJsonValue* LogVal = Snap->Find("log");
		const FDogJsonValue* HashesVal = Snap->Find("hashAt");
		const FDogJsonValue* StateVal = Snap->Find("state");
		if (!SeedVal || !SeedVal->IsInteger() ||
			!LogVal || !LogVal->IsArray() ||
			!HashesVal || !HashesVal->IsArray() ||
			!StateVal)
		{
			return ErrorReply("usage", "snapshot is not one this host made");
		}
		const int64 NextSeed = SeedVal->AsInt64();
		bool bNextHasData = false;
		FDogJsonValue NextDataArg;
		if (const FDogJsonValue* DVal = Snap->Find("data"); DVal && !DVal->IsNull())
		{
			bNextHasData = true;
			NextDataArg = *DVal;
		}
		FData NextData = Adapter.ResolveData(static_cast<int32>(NextSeed), bNextHasData ? &NextDataArg : nullptr);
		FState NextState = Adapter.DecodeState(*StateVal);
		const auto& LogItems = LogVal->AsArray();
		const auto& HashItems = HashesVal->AsArray();
		if (HashItems.size() != LogItems.size() + 1u)
		{
			return ErrorReply("usage", "snapshot hash mismatch");
		}
		const std::string Computed = ComputeHash(NextState);
		if (!HashItems[LogItems.size()].IsString() || HashItems[LogItems.size()].AsString() != Computed)
		{
			return ErrorReply("usage", "snapshot hash mismatch");
		}
		int32 NextStride = Checkpoints.GetStride();
		if (const FDogJsonValue* StrideVal = Snap->Find("stride"); StrideVal && StrideVal->IsInteger() && StrideVal->AsInt64() >= 1)
		{
			NextStride = static_cast<int32>(StrideVal->AsInt64());
		}
		TDogLog<FCommand> RebuiltLog;
		for (const FDogJsonValue& BatchVal : LogItems)
		{
			if (!BatchVal.IsArray())
			{
				return ErrorReply("usage", "snapshot log batch is invalid");
			}
			TArray<FCommand> Cmds = DecodeBatch(BatchVal);
			RebuiltLog = RebuiltLog.Append(TConstArrayView<FCommand>(Cmds));
		}
		TDogCheckpointLog<FState, FCommand> NextCheckpoints(NextStride);
		NextCheckpoints.Load(RebuiltLog, Adapter.Sim, NextData);
		std::vector<std::string> NextHashes;
		NextHashes.reserve(HashItems.size());
		for (const FDogJsonValue& H : HashItems)
		{
			if (!H.IsString()) return ErrorReply("usage", "snapshot hash is invalid");
			NextHashes.push_back(H.AsString());
		}
		Seed = NextSeed;
		bHasDataArg = bNextHasData;
		DataArg = std::move(NextDataArg);
		Data = std::move(NextData);
		State = std::move(NextState);
		Checkpoints = std::move(NextCheckpoints);
		HashAt = std::move(NextHashes);

		FDogJsonValue Reply = FDogJsonValue::MakeObject();
		Reply.Set("ok", FDogJsonValue::MakeBool(true));
		Reply.Set("tick", FDogJsonValue::MakeInt(GetTick()));
		Reply.Set("hash", FDogJsonValue::MakeString(HashAt[static_cast<size_t>(GetTick())]));
		return Reply;
	}

	FDogJsonValue HandleState(const FDogJsonValue& Request)
	{
		FDogJsonValue Err;
		if (!CheckAllowedFields(Request, "state", {}, Err)) return Err;
		if (!bLive) return ErrorReply("usage", "reset first");
		FDogJsonValue Reply = FDogJsonValue::MakeObject();
		Reply.Set("ok", FDogJsonValue::MakeBool(true));
		Reply.Set("tick", FDogJsonValue::MakeInt(GetTick()));
		Reply.Set("state", Adapter.EncodeState(State));
		return Reply;
	}

	FDogJsonValue HandleAssert(const FDogJsonValue& Request)
	{
		FDogJsonValue Err;
		if (!CheckAllowedFields(Request, "assert", { "ids" }, Err)) return Err;
		if (!bLive) return ErrorReply("usage", "reset first");
		const FDogJsonValue* IdsVal = Request.Find("ids");
		if (!IdsVal || !IdsVal->IsArray())
		{
			return ErrorReply("usage", "assert needs ids array");
		}
		FDogJsonValue Results = FDogJsonValue::MakeArray();
		for (const FDogJsonValue& IdVal : IdsVal->AsArray())
		{
			if (!IdVal.IsString()) return ErrorReply("usage", "ids must be strings");
			const std::string& Id = IdVal.AsString();
			auto It = AssertionMap.find(Id);
			if (It == AssertionMap.end())
			{
				return ErrorReply("usage", "unknown assertion " + Id);
			}
			const FDogAssertionResult Verdict = It->second.Check(State);
			FDogJsonValue Item = FDogJsonValue::MakeObject();
			Item.Set("id", FDogJsonValue::MakeString(Id));
			Item.Set("pass", FDogJsonValue::MakeBool(Verdict.bPass));
			if (Verdict.bHasMessage) Item.Set("message", FDogJsonValue::MakeString(Verdict.Message));
			if (Verdict.bHasExpected) Item.Set("expected", Verdict.Expected);
			if (Verdict.bHasActual) Item.Set("actual", Verdict.Actual);
			Results.Add(std::move(Item));
		}
		FDogJsonValue Reply = FDogJsonValue::MakeObject();
		Reply.Set("ok", FDogJsonValue::MakeBool(true));
		Reply.Set("tick", FDogJsonValue::MakeInt(GetTick()));
		Reply.Set("results", std::move(Results));
		return Reply;
	}

	FDogJsonValue HandleFrame(const FDogJsonValue& Request)
	{
		FDogJsonValue Err;
		if (!CheckAllowedFields(
			Request,
			"frame",
			{ "layers", "out_dir", "width", "height", "warm", "hidden_ids", "hide_primary_ids", "crop", "require_settled", "camera" },
			Err))
		{
			return Err;
		}
		if (!bLive) return ErrorReply("usage", "reset first");
		const FDogJsonValue* LayersVal = Request.Find("layers");
		const FDogJsonValue* OutDirVal = Request.Find("out_dir");
		if (!LayersVal || !LayersVal->IsArray() || !OutDirVal || !OutDirVal->IsString())
		{
			return ErrorReply("usage", "frame requires layers and out_dir");
		}
		FDogCaptureRequest CaptureReq;
		CaptureReq.Layers.Reset();
		for (const FDogJsonValue& LVal : LayersVal->AsArray())
		{
			EDogCaptureLayer ParsedLayer = EDogCaptureLayer::Color;
			if (!LVal.IsString() || !DogTryParseCaptureLayer(LVal.AsString(), ParsedLayer))
			{
				return ErrorReply("usage", "invalid frame layer");
			}
			CaptureReq.Layers.Add(ParsedLayer);
		}
		if (CaptureReq.Layers.IsEmpty())
		{
			CaptureReq.Layers.Add(EDogCaptureLayer::Color);
		}
		if (const FDogJsonValue* WidthVal = Request.Find("width"))
		{
			if (!WidthVal->IsInteger() || WidthVal->AsInt64() < 1) return ErrorReply("usage", "width must be >= 1");
			CaptureReq.Width = WidthVal->AsInt32();
		}
		if (const FDogJsonValue* HeightVal = Request.Find("height"))
		{
			if (!HeightVal->IsInteger() || HeightVal->AsInt64() < 1) return ErrorReply("usage", "height must be >= 1");
			CaptureReq.Height = HeightVal->AsInt32();
		}
		if (const FDogJsonValue* WarmVal = Request.Find("warm"))
		{
			if (!WarmVal->IsInteger() || WarmVal->AsInt64() < 0) return ErrorReply("usage", "warm must be >= 0");
			CaptureReq.WarmupFrames = WarmVal->AsInt32();
		}
		auto AppendHidden = [&](const char* FieldName) -> bool
		{
			if (const FDogJsonValue* Arr = Request.Find(FieldName))
			{
				if (!Arr->IsArray()) return false;
				for (const FDogJsonValue& Item : Arr->AsArray())
				{
					if (!Item.IsString()) return false;
					CaptureReq.HiddenKeys.Add(DogFromStdString(Item.AsString()));
				}
			}
			return true;
		};
		if (!AppendHidden("hidden_ids") || !AppendHidden("hide_primary_ids"))
		{
			return ErrorReply("usage", "hidden_ids and hide_primary_ids must be string arrays");
		}
		if (const FDogJsonValue* CropVal = Request.Find("crop"))
		{
			if (!CropVal->IsObject()) return ErrorReply("usage", "crop must be {x, y, width, height}");
			const FDogJsonValue* Cx = CropVal->Find("x");
			const FDogJsonValue* Cy = CropVal->Find("y");
			const FDogJsonValue* Cw = CropVal->Find("width");
			const FDogJsonValue* Ch = CropVal->Find("height");
			if (!Cx || !Cx->IsInteger() || !Cy || !Cy->IsInteger() || !Cw || !Cw->IsInteger() || !Ch || !Ch->IsInteger())
			{
				return ErrorReply("usage", "crop must be {x, y, width, height}");
			}
			const FDogCropRect Rect{ Cx->AsInt32(), Cy->AsInt32(), Cw->AsInt32(), Ch->AsInt32() };
			if (!Rect.IsValid()) return ErrorReply("usage", "crop coordinates out of range");
			if (!Rect.FitsIn(CaptureReq.Width, CaptureReq.Height)) return ErrorReply("usage", "crop exceeds frame bounds");
			CaptureReq.SetCrop(Rect);
		}
		if (const FDogJsonValue* ReqSettledVal = Request.Find("require_settled"))
		{
			if (!ReqSettledVal->IsBool()) return ErrorReply("usage", "require_settled must be boolean");
			CaptureReq.bRequireSettled = ReqSettledVal->AsBool();
		}
		FDogCaptureFence& Fence = GetFence();
		if (CaptureReq.bRequireSettled && !Fence.IsSettled())
		{
			const FDogCaptureReadiness R = Fence.GetReadiness();
			return ErrorReply(
				"usage",
				"capture fence not settled: assets=" + std::to_string(R.PendingAssets) +
				", mips=" + std::to_string(R.PendingMips) +
				", shaders=" + std::to_string(R.PendingShaders) +
				", warmup=" + std::to_string(R.TemporalWarmupRemaining));
		}
		const FDogFrameOutput Output = Adapter.RenderFrame
			? Adapter.RenderFrame(CaptureReq, OutDirVal->AsString(), GetTick(), State, Fence)
			: DefaultRenderFrame(CaptureReq, OutDirVal->AsString(), GetTick(), Fence);
		const FDogFrameTelemetry& T = Output.Telemetry;
		FDogJsonValue TelJson = FDogJsonValue::MakeObject();
		TelJson.Set("tick", FDogJsonValue::MakeInt(T.Tick));
		TelJson.Set("draw_calls", FDogJsonValue::MakeInt(T.DrawCalls));
		TelJson.Set("set_pass_calls", FDogJsonValue::MakeInt(T.SetPassCalls));
		TelJson.Set("triangles", FDogJsonValue::MakeInt(T.Triangles));
		TelJson.Set("vram_bytes", FDogJsonValue::MakeInt(T.VramBytes));
		TelJson.Set("frame_time_ns", FDogJsonValue::MakeInt(T.FrameTimeNs));
		TelJson.Set("settled", FDogJsonValue::MakeBool(T.bSettled));

		FDogJsonValue Reply = FDogJsonValue::MakeObject();
		Reply.Set("ok", FDogJsonValue::MakeBool(true));
		Reply.Set("tick", FDogJsonValue::MakeInt(GetTick()));
		Reply.Set("manifest", FDogJsonValue::MakeString(Output.ManifestPath));
		Reply.Set("telemetry", std::move(TelJson));
		return Reply;
	}

	FDogJsonValue HandleBye(const FDogJsonValue& Request, bool& bOutShouldClose)
	{
		FDogJsonValue Err;
		if (!CheckAllowedFields(Request, "bye", {}, Err)) return Err;
		bOutShouldClose = true;
		const int32 T = GetTick();
		const std::string Digest = static_cast<size_t>(T) < HashAt.size()
			? HashAt[static_cast<size_t>(T)]
			: DogSha256Prefixed("null");
		bLive = false;
		FDogJsonValue Reply = FDogJsonValue::MakeObject();
		Reply.Set("ok", FDogJsonValue::MakeBool(true));
		Reply.Set("tick", FDogJsonValue::MakeInt(T));
		Reply.Set("hash", FDogJsonValue::MakeString(Digest));
		return Reply;
	}

	TArray<FCommand> DecodeBatch(const FDogJsonValue& BatchVal) const
	{
		TArray<FCommand> Out;
		Out.Reserve(static_cast<int32>(BatchVal.AsArray().size()));
		for (const FDogJsonValue& Item : BatchVal.AsArray())
		{
			Out.Add(Adapter.DecodeCommand(Item));
		}
		return Out;
	}

	std::string ComputeHash(const FState& S) const
	{
		if (Adapter.HashState)
		{
			return Adapter.HashState(S);
		}
		return DogSha256Prefixed(Adapter.EncodeState(S).ToJson());
	}

	bool CheckAllowedFields(
		const FDogJsonValue& Request,
		const std::string& Op,
		std::initializer_list<const char*> Allowed,
		FDogJsonValue& OutErr) const
	{
		for (const auto& Entry : Request.AsObject())
		{
			if (Entry.first == "op") continue;
			bool bAllowed = false;
			for (const char* Name : Allowed)
			{
				if (Entry.first == Name)
				{
					bAllowed = true;
					break;
				}
			}
			if (!bAllowed)
			{
				OutErr = ErrorReply("usage", Op + " takes no field " + Entry.first);
				return false;
			}
		}
		return true;
	}

	FDogJsonValue ErrorReply(const std::string& Kind, const std::string& Message) const
	{
		FDogJsonValue Err = FDogJsonValue::MakeObject();
		Err.Set("kind", FDogJsonValue::MakeString(Kind));
		Err.Set("message", FDogJsonValue::MakeString(Message));
		if (bLive) Err.Set("tick", FDogJsonValue::MakeInt(GetTick()));
		FDogJsonValue Reply = FDogJsonValue::MakeObject();
		Reply.Set("ok", FDogJsonValue::MakeBool(false));
		Reply.Set("error", std::move(Err));
		return Reply;
	}

	static FDogFrameOutput DefaultRenderFrame(
		const FDogCaptureRequest& Req,
		const std::string& OutDir,
		int32 Tick,
		const FDogCaptureFence& Fence)
	{
		const std::filesystem::path DirPath(OutDir);
		std::filesystem::create_directories(DirPath);
		const std::filesystem::path ManifestPath = DirPath / "manifest.json";
		FDogJsonValue LayerNames = FDogJsonValue::MakeArray();
		for (EDogCaptureLayer Layer : Req.Layers)
		{
			LayerNames.Add(FDogJsonValue::MakeString(DogCaptureLayerToWireName(Layer)));
		}
		FDogJsonValue Manifest = FDogJsonValue::MakeObject();
		Manifest.Set("tick", FDogJsonValue::MakeInt(Tick));
		Manifest.Set("width", FDogJsonValue::MakeInt(Req.bHasCrop ? Req.Crop.Width : Req.Width));
		Manifest.Set("height", FDogJsonValue::MakeInt(Req.bHasCrop ? Req.Crop.Height : Req.Height));
		Manifest.Set("layers", std::move(LayerNames));
		Manifest.Set("settled", FDogJsonValue::MakeBool(Fence.IsSettled()));
		{
			std::ofstream File(ManifestPath, std::ios::binary | std::ios::trunc);
			const std::string Payload = Manifest.ToJson();
			File.write(Payload.data(), static_cast<std::streamsize>(Payload.size()));
		}
		FDogFrameTelemetry Tel;
		Tel.Tick = Tick;
		Tel.DrawCalls = Req.Layers.Num();
		Tel.SetPassCalls = Req.Layers.Num();
		Tel.Triangles = 0;
		Tel.VramBytes = static_cast<int64>(Req.Width) * static_cast<int64>(Req.Height) * 4;
		Tel.FrameTimeNs = 1000;
		Tel.bSettled = Fence.IsSettled();
		return FDogFrameOutput{ ManifestPath.string(), Tel };
	}

	FAdapter Adapter;
	std::unordered_map<std::string, TDogAssertion<FState>> AssertionMap;
	std::vector<std::string> HashAt;
	TDogCheckpointLog<FState, FCommand> Checkpoints;
	FDogCaptureFence OwnedFence;
	FData Data{};
	FState State{};
	FDogJsonValue DataArg;
	bool bHasDataArg = false;
	int64 Seed = 0;
	bool bLive = false;
};

class FDogTcpServer
{
public:
	using FHandlerFactory = std::function<std::unique_ptr<IDogBridgeHandler>()>;

#ifdef _WIN32
	using FSocketHandle = SOCKET;
	static constexpr FSocketHandle InvalidSocketHandle = INVALID_SOCKET;
#else
	using FSocketHandle = int;
	static constexpr FSocketHandle InvalidSocketHandle = -1;
#endif

	explicit FDogTcpServer(FHandlerFactory InFactory, uint16_t InRequestedPort = 0)
		: Factory(std::move(InFactory))
		, RequestedPort(InRequestedPort)
	{
		check(Factory);
	}

	~FDogTcpServer()
	{
		Stop();
	}

	FDogTcpServer(const FDogTcpServer&) = delete;
	FDogTcpServer& operator=(const FDogTcpServer&) = delete;

	uint16_t GetPort() const
	{
		return BoundPort;
	}

	bool Start()
	{
		if (bRunning.load()) return true;
		EnsureSocketInit();
		ListenSock = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
		if (ListenSock == InvalidSocketHandle) return false;

		int Opt = 1;
		::setsockopt(ListenSock, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&Opt), sizeof(Opt));

		sockaddr_in Addr{};
		Addr.sin_family = AF_INET;
		Addr.sin_addr.s_addr = ::htonl(INADDR_LOOPBACK);
		Addr.sin_port = ::htons(RequestedPort);
		if (::bind(ListenSock, reinterpret_cast<const sockaddr*>(&Addr), sizeof(Addr)) != 0)
		{
			CloseSocket(ListenSock);
			ListenSock = InvalidSocketHandle;
			return false;
		}
		sockaddr_in BoundAddr{};
#ifdef _WIN32
		int AddrLen = static_cast<int>(sizeof(BoundAddr));
#else
		socklen_t AddrLen = static_cast<socklen_t>(sizeof(BoundAddr));
#endif
		if (::getsockname(ListenSock, reinterpret_cast<sockaddr*>(&BoundAddr), &AddrLen) != 0)
		{
			CloseSocket(ListenSock);
			ListenSock = InvalidSocketHandle;
			return false;
		}
		BoundPort = ::ntohs(BoundAddr.sin_port);
		if (::listen(ListenSock, 16) != 0)
		{
			CloseSocket(ListenSock);
			ListenSock = InvalidSocketHandle;
			return false;
		}
		bRunning.store(true);
		AcceptThread = std::thread([this]() { AcceptLoop(); });
		return true;
	}

	void Stop()
	{
		if (!bRunning.exchange(false))
		{
			return;
		}
		if (ListenSock != InvalidSocketHandle)
		{
			CloseSocket(ListenSock);
			ListenSock = InvalidSocketHandle;
		}
		{
			std::lock_guard<std::mutex> Lock(Mutex);
			for (FSocketHandle S : ClientSocks)
			{
				CloseSocket(S);
			}
			ClientSocks.clear();
		}
		if (AcceptThread.joinable())
		{
			AcceptThread.join();
		}
		std::vector<std::thread> ThreadsToJoin;
		{
			std::lock_guard<std::mutex> Lock(Mutex);
			ThreadsToJoin = std::move(ClientThreads);
			ClientThreads.clear();
		}
		for (std::thread& T : ThreadsToJoin)
		{
			if (T.joinable()) T.join();
		}
	}

private:
	static void EnsureSocketInit()
	{
#ifdef _WIN32
		static std::once_flag InitFlag;
		std::call_once(InitFlag, []()
		{
			WSADATA WsaData{};
			::WSAStartup(MAKEWORD(2, 2), &WsaData);
		});
#endif
	}

	static void CloseSocket(FSocketHandle Sock)
	{
		if (Sock == InvalidSocketHandle) return;
#ifdef _WIN32
		::closesocket(Sock);
#else
		::close(Sock);
#endif
	}

	static bool SendAll(FSocketHandle Sock, const std::string& Data)
	{
		size_t Sent = 0;
		while (Sent < Data.size())
		{
#ifdef _WIN32
			const int Chunk = ::send(Sock, Data.data() + Sent, static_cast<int>(Data.size() - Sent), 0);
#else
			const ssize_t Chunk = ::send(Sock, Data.data() + Sent, Data.size() - Sent, 0);
#endif
			if (Chunk <= 0) return false;
			Sent += static_cast<size_t>(Chunk);
		}
		return true;
	}

	void AcceptLoop()
	{
		while (bRunning.load())
		{
			const FSocketHandle Client = ::accept(ListenSock, nullptr, nullptr);
			if (Client == InvalidSocketHandle)
			{
				break;
			}
			std::lock_guard<std::mutex> Lock(Mutex);
			if (!bRunning.load())
			{
				CloseSocket(Client);
				break;
			}
			ClientSocks.push_back(Client);
			ClientThreads.emplace_back([this, Client]() { HandleClient(Client); });
		}
	}

	void HandleClient(FSocketHandle Client)
	{
		std::unique_ptr<IDogBridgeHandler> Handler = Factory();
		std::string Buffer;
		char Chunk[4096];
		bool bDone = false;
		while (!bDone && bRunning.load())
		{
#ifdef _WIN32
			const int RecvLen = ::recv(Client, Chunk, static_cast<int>(sizeof(Chunk)), 0);
#else
			const ssize_t RecvLen = ::recv(Client, Chunk, sizeof(Chunk), 0);
#endif
			if (RecvLen <= 0) break;
			Buffer.append(Chunk, static_cast<size_t>(RecvLen));
			size_t Pos = 0;
			while (true)
			{
				const size_t Newline = Buffer.find('\n', Pos);
				if (Newline == std::string::npos) break;
				std::string Line = Buffer.substr(Pos, Newline - Pos);
				Pos = Newline + 1u;
				if (!Line.empty() && Line.back() == '\r') Line.pop_back();
				if (Line.empty()) continue;
				bool bShouldClose = false;
				std::string Reply = Handler->HandleLine(Line, bShouldClose);
				Reply.push_back('\n');
				if (!SendAll(Client, Reply) || bShouldClose)
				{
					bDone = true;
					break;
				}
			}
			if (Pos > 0)
			{
				Buffer.erase(0, Pos);
			}
		}
		{
			std::lock_guard<std::mutex> Lock(Mutex);
			for (size_t I = 0; I < ClientSocks.size(); ++I)
			{
				if (ClientSocks[I] == Client)
				{
					ClientSocks.erase(ClientSocks.begin() + static_cast<std::ptrdiff_t>(I));
					break;
				}
			}
		}
		CloseSocket(Client);
	}

	FHandlerFactory Factory;
	uint16_t RequestedPort = 0;
	uint16_t BoundPort = 0;
	FSocketHandle ListenSock = InvalidSocketHandle;
	std::atomic<bool> bRunning{ false };
	std::mutex Mutex;
	std::vector<FSocketHandle> ClientSocks;
	std::vector<std::thread> ClientThreads;
	std::thread AcceptThread;
};
