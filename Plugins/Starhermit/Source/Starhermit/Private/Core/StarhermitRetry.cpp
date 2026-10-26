// Copyright (c) 2026 Starhermit. MIT License.
#include "Core/StarhermitRetry.h"

#include "Core/StarhermitText.h"

#include <cmath>

double FStarhermitRandom::NextDouble()
{
	// xorshift64*: plenty for jitter, and identical on every platform.
	State ^= State >> 12;
	State ^= State << 25;
	State ^= State >> 27;
	const uint64 Value = State * 2685821657736338717ULL;
	return static_cast<double>(Value >> 11) * (1.0 / 9007199254740992.0);
}

FStarhermitRetryBudget::FStarhermitRetryBudget(double InCapacity, double InRefillPerSecond)
	: Capacity(InCapacity)
	, RefillPerSecond(InRefillPerSecond)
	, Tokens(InCapacity)
{
}

bool FStarhermitRetryBudget::TryConsume(double Now)
{
	if (LastRefill < 0) LastRefill = Now;
	const double Elapsed = Now - LastRefill;
	if (Elapsed > 0)
	{
		Tokens = FMath::Min(Capacity, Tokens + Elapsed * RefillPerSecond);
		LastRefill = Now;
	}
	if (Tokens < 1.0) return false;
	Tokens -= 1.0;
	return true;
}

bool FStarhermitRetryPolicy::IsTransientStatus(int32 Status)
{
	switch (Status)
	{
	case 408:
	case 429:
	case 500:
	case 502:
	case 503:
	case 504:
		return true;
	default:
		return false;
	}
}

bool FStarhermitRetryPolicy::ShouldRetry(
	const FStarhermitRetrySettings& Settings,
	int32 Attempt,
	const FStarhermitAttemptOutcome& Outcome,
	FStarhermitRandom& Random,
	FStarhermitRetryBudget& Budget,
	double Now,
	double& OutDelaySeconds)
{
	OutDelaySeconds = 0;
	if (Attempt >= Settings.MaxAttempts) return false;
	if (!Outcome.bReplayable) return false;
	if (!(Outcome.bTimedOut || Outcome.bTransportFailed || IsTransientStatus(Outcome.Status))) return false;

	if (Settings.bRespectRetryAfter && Outcome.RetryAfterSeconds.IsSet())
	{
		if (Outcome.RetryAfterSeconds.GetValue() > Settings.MaxRetryAfterSeconds) return false;
		OutDelaySeconds = Outcome.RetryAfterSeconds.GetValue();
	}
	else
	{
		OutDelaySeconds = ComputeBackoff(Settings, Attempt, Random);
	}

	return Budget.TryConsume(Now);
}

double FStarhermitRetryPolicy::ComputeBackoff(const FStarhermitRetrySettings& Settings, int32 Attempt, FStarhermitRandom& Random)
{
	const int32 Exponent = FMath::Min(FMath::Max(Attempt - 1, 0), 16);
	const double Scaled = Settings.BaseDelaySeconds * std::pow(2.0, Exponent);
	const double Capped = FMath::Min(Scaled, Settings.MaxDelaySeconds);
	const double Jitter = (Random.NextDouble() * 2.0 - 1.0) * Settings.JitterFactor;
	return FMath::Max(0.0, Capped * (1.0 + Jitter));
}

TOptional<double> FStarhermitRetryPolicy::ParseRetryAfter(const FString& HeaderValue, const FDateTime& UtcNow)
{
	const FString Value = HeaderValue.TrimStartAndEnd();
	if (Value.IsEmpty()) return TOptional<double>();

	double Seconds;
	if (FStarhermitText::TryParseDouble(Value, Seconds))
		return Seconds <= 0 ? 0.0 : Seconds;

	// IMF-fixdate: "Sun, 06 Nov 1994 08:49:37 GMT".
	TArray<FString> Parts;
	Value.ParseIntoArray(Parts, TEXT(" "), true);
	if (Parts.Num() != 6) return TOptional<double>();

	static const TCHAR* Months[] = {TEXT("Jan"), TEXT("Feb"), TEXT("Mar"), TEXT("Apr"), TEXT("May"), TEXT("Jun"),
		TEXT("Jul"), TEXT("Aug"), TEXT("Sep"), TEXT("Oct"), TEXT("Nov"), TEXT("Dec")};
	int32 Month = 0;
	for (int32 I = 0; I < 12; ++I)
		if (Parts[2].Equals(Months[I], ESearchCase::IgnoreCase)) Month = I + 1;
	int64 Day, Year;
	if (Month == 0 || !FStarhermitText::TryParseInt64(Parts[1], Day) || !FStarhermitText::TryParseInt64(Parts[3], Year))
		return TOptional<double>();

	const FString MonthText = Month < 10 ? FString(TEXT("0")) + FStarhermitText::FromInt64(Month) : FStarhermitText::FromInt64(Month);
	const FString DayText = Day < 10 ? FString(TEXT("0")) + FStarhermitText::FromInt64(Day) : FStarhermitText::FromInt64(Day);
	FDateTime When;
	if (!FStarhermitText::TryParseIso8601(FStarhermitText::FromInt64(Year) + TEXT("-") + MonthText + TEXT("-") + DayText + TEXT("T") + Parts[4] + TEXT("Z"), When))
		return TOptional<double>();

	const double Delta = static_cast<double>(When.GetTicks() - UtcNow.GetTicks()) / 10000000.0;
	return Delta <= 0 ? 0.0 : Delta;
}
