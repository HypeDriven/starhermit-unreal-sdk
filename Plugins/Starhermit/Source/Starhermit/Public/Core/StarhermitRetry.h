// Copyright (c) 2026 Starhermit. MIT License.
#pragma once

#include "CoreMinimal.h"
#include "Core/StarhermitOptions.h"

/** A small deterministic PRNG for jitter: seedable in tests, no global state. */
class STARHERMIT_API FStarhermitRandom
{
public:
	explicit FStarhermitRandom(uint64 Seed = 0x9E3779B97F4A7C15ULL) : State(Seed ? Seed : 1) {}

	/** Uniform in [0, 1). */
	double NextDouble();

private:
	uint64 State;
};

/**
 * Bounds the retries and reconnects one client may spend, so that several callers cannot turn one
 * outage into a retry storm.
 */
class STARHERMIT_API FStarhermitRetryBudget
{
public:
	FStarhermitRetryBudget(double InCapacity, double InRefillPerSecond);

	/** Takes one token at time Now (monotonic seconds); false when the bucket is empty. */
	bool TryConsume(double Now);

private:
	double Capacity;
	double RefillPerSecond;
	double Tokens;
	double LastRefill = -1.0;
};

/** What one attempt produced, as the retry decision sees it. */
struct STARHERMIT_API FStarhermitAttemptOutcome
{
	int32 Status = 0;
	bool bTransportFailed = false;
	bool bTimedOut = false;
	/** Idempotent, and the body can be sent again. */
	bool bReplayable = false;
	/** The server's Retry-After, in seconds. */
	TOptional<double> RetryAfterSeconds;
};

struct STARHERMIT_API FStarhermitRetryPolicy
{
	/**
	 * Whether attempt number Attempt (1-based) should be retried, and after how long. Only
	 * connection failures, timeouts, 408, 429, 500, 502, 503 and 504 qualify; 403, 404, 409, 412,
	 * 413, 507 and validation failures never do.
	 */
	static bool ShouldRetry(
		const FStarhermitRetrySettings& Settings,
		int32 Attempt,
		const FStarhermitAttemptOutcome& Outcome,
		FStarhermitRandom& Random,
		FStarhermitRetryBudget& Budget,
		double Now,
		double& OutDelaySeconds);

	static bool IsTransientStatus(int32 Status);

	/** Exponential backoff with proportional jitter, capped. */
	static double ComputeBackoff(const FStarhermitRetrySettings& Settings, int32 Attempt, FStarhermitRandom& Random);

	/** Reads Retry-After as delta-seconds or an HTTP date, relative to UtcNow. */
	static TOptional<double> ParseRetryAfter(const FString& HeaderValue, const FDateTime& UtcNow);
};
