#pragma once
#include "EngineStubs.h"
class FTickerDelegate
{
public:
	template <typename F> static FTickerDelegate CreateLambda(F&&) { return FTickerDelegate(); }
};
class FTSTicker
{
public:
	class FDelegateHandle { public: bool IsValid() const { return true; } void Reset() {} };
	static FTSTicker& GetCoreTicker() { static FTSTicker T; return T; }
	FDelegateHandle AddTicker(const FTickerDelegate&, float InDelay = 0.0f) { return FDelegateHandle(); }
	void RemoveTicker(FDelegateHandle) {}
};
