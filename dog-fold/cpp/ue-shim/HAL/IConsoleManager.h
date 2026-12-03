#pragma once

#include <string>
#include <unordered_map>
#include "CoreMinimal.h"

class IConsoleVariable
{
public:
	int32 GetInt() const { return IntValue; }
	float GetFloat() const { return FloatValue; }
	const std::string& GetString() const { return StringValue; }

	void Set(int32 Value) { IntValue = Value; FloatValue = static_cast<float>(Value); }
	void Set(float Value) { FloatValue = Value; IntValue = static_cast<int32>(Value); }
	void Set(const TCHAR* Value) { StringValue = Value ? Value : ""; }

private:
	int32 IntValue = 0;
	float FloatValue = 0.f;
	std::string StringValue;
};

class IConsoleManager
{
public:
	static IConsoleManager& Get()
	{
		static IConsoleManager Instance;
		return Instance;
	}

	IConsoleVariable* FindConsoleVariable(const TCHAR* Name)
	{
		if (!Name) return nullptr;
		auto It = Vars.find(std::string(Name));
		return It == Vars.end() ? nullptr : &It->second;
	}

	const IConsoleVariable* FindConsoleVariable(const TCHAR* Name) const
	{
		if (!Name) return nullptr;
		auto It = Vars.find(std::string(Name));
		return It == Vars.end() ? nullptr : &It->second;
	}

	IConsoleVariable& RegisterVariable(const TCHAR* Name)
	{
		return Vars[std::string(Name ? Name : "")];
	}

private:
	std::unordered_map<std::string, IConsoleVariable> Vars;
};
