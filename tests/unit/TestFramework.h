// A minimal self-registering test framework, so the engine-independent code is tested with nothing
// but a C++ compiler. Each TEST body runs in isolation; a failed CHECK records and continues.
#pragma once

#include "CoreMinimal.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

namespace StarhermitTest
{
	struct FCase
	{
		const char* Suite;
		const char* Name;
		std::function<void()> Body;
	};

	inline std::vector<FCase>& Registry()
	{
		static std::vector<FCase> Cases;
		return Cases;
	}

	inline int& Failures()
	{
		static int Count = 0;
		return Count;
	}

	inline const FCase*& Current()
	{
		static const FCase* Case = nullptr;
		return Case;
	}

	struct FRegistrar
	{
		FRegistrar(const char* Suite, const char* Name, std::function<void()> Body) { Registry().push_back({Suite, Name, std::move(Body)}); }
	};

	inline void Fail(const char* File, int Line, const std::string& Message)
	{
		++Failures();
		std::printf("  FAIL %s.%s (%s:%d): %s\n", Current() ? Current()->Suite : "?", Current() ? Current()->Name : "?", File, Line, Message.c_str());
	}

	inline std::string Show(const FString& V) { return "\"" + V.StubToUtf8() + "\""; }
	inline std::string Show(const char* V) { return std::string("\"") + V + "\""; }
	inline std::string Show(const TCHAR* V) { return Show(FString(V)); }
	inline std::string Show(bool V) { return V ? "true" : "false"; }
	template <typename T>
	std::string Show(const T& V)
	{
		if constexpr (std::is_arithmetic_v<T> || std::is_enum_v<T>) return std::to_string(static_cast<long long>(V));
		else return "<value>";
	}
	inline std::string Show(double V) { return std::to_string(V); }

	template <typename A, typename B>
	bool Same(const A& X, const B& Y) { return X == Y; }
	// Case-sensitive comparison for strings: FString's own == ignores case, which a test must not.
	inline bool Same(const FString& X, const FString& Y) { return X.Equals(Y, ESearchCase::CaseSensitive); }
	inline bool Same(const FString& X, const TCHAR* Y) { return X.Equals(FString(Y), ESearchCase::CaseSensitive); }
}

#define ST_CONCAT2(A, B) A##B
#define ST_CONCAT(A, B) ST_CONCAT2(A, B)
#define TEST(Suite, Name) \
	static void ST_CONCAT(Test_, ST_CONCAT(Suite, ST_CONCAT(_, Name)))(); \
	static StarhermitTest::FRegistrar ST_CONCAT(Reg_, ST_CONCAT(Suite, ST_CONCAT(_, Name)))(#Suite, #Name, &ST_CONCAT(Test_, ST_CONCAT(Suite, ST_CONCAT(_, Name)))); \
	static void ST_CONCAT(Test_, ST_CONCAT(Suite, ST_CONCAT(_, Name)))()

#define CHECK(Expr) \
	do { if (!(Expr)) StarhermitTest::Fail(__FILE__, __LINE__, "CHECK(" #Expr ")"); } while (0)

#define CHECK_EQ(Actual, Expected) \
	do { \
		const auto& StActual = (Actual); \
		const auto& StExpected = (Expected); \
		if (!StarhermitTest::Same(StActual, StExpected)) \
			StarhermitTest::Fail(__FILE__, __LINE__, std::string(#Actual " == " #Expected ": got ") + StarhermitTest::Show(StActual) + ", expected " + StarhermitTest::Show(StExpected)); \
	} while (0)

#define REQUIRE(Expr) \
	do { if (!(Expr)) { StarhermitTest::Fail(__FILE__, __LINE__, "REQUIRE(" #Expr ")"); return; } } while (0)
