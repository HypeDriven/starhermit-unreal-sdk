// Copyright (c) 2026 Starhermit. MIT License.
#pragma once

#include "CoreMinimal.h"
#include "Core/StarhermitPlatform.h"

/** Retry tuning. Only idempotent requests with replayable bodies are ever retried. */
struct STARHERMIT_API FStarhermitRetrySettings
{
	/** Total attempts including the first; 1 disables retries. */
	int32 MaxAttempts = 3;
	double BaseDelaySeconds = 0.25;
	double MaxDelaySeconds = 8.0;
	/** Proportional jitter: 0.25 spreads each delay over +/-25%. */
	double JitterFactor = 0.25;
	bool bRespectRetryAfter = true;
	/** A Retry-After longer than this is not waited out; the error is returned instead. */
	double MaxRetryAfterSeconds = 30.0;
	/** Token bucket shared by every request and reconnect of one client. */
	double BudgetCapacity = 30.0;
	double BudgetRefillPerSecond = 1.0;
};

/**
 * Everything a client is configured with. Defaults are production-safe; the adapters are filled in
 * by the engine module (UStarhermitSubsystem) or by a test.
 */
struct STARHERMIT_API FStarhermitOptions
{
	/** REST base, ending in /api/v1/. */
	FString ApiBaseUrl = TEXT("https://api.starhermit.com/api/v1/");

	/** WebSocket base, ending in /ws/v1/. Empty derives it from ApiBaseUrl (https -> wss). */
	FString WebSocketBaseUrl;

	/** The game this build belongs to, used where an operation needs a slug and none is given. */
	FString GameSlug;

	double RequestTimeoutSeconds = 30.0;
	double ConnectTimeoutSeconds = 15.0;

	/** A session within this many seconds of expiry is refreshed before use. */
	double TokenRefreshLeewaySeconds = 60.0;

	FStarhermitRetrySettings Retry;

	/** Per-connection cap on messages queued while a socket (re)connects. */
	int32 MaxOutboundQueuedMessages = 256;
	int32 MaxOutgoingMessageBytes = 1024 * 1024;

	/** Error bodies kept for diagnostics are cut to this many characters. */
	int32 MaxDiagnosticBodyCharacters = 2048;

	/** Permits http:// and ws:// for a development endpoint. Never disables certificate checks. */
	bool bAllowInsecureTransport = false;

	/** Appended to the User-Agent, e.g. "MyGame/1.2". */
	FString UserAgentSuffix;

	EStarhermitLogLevel LogLevel = EStarhermitLogLevel::Warning;

	TSharedPtr<IStarhermitHttpTransport> Transport;
	TSharedPtr<IStarhermitScheduler> Scheduler;
	TSharedPtr<IStarhermitWebSocketFactory> WebSocketFactory;
	TSharedPtr<IStarhermitTokenStore> TokenStore;
	TSharedPtr<IStarhermitLogger> Logger;
	TSharedPtr<IStarhermitTelemetrySink> Telemetry;
	TSharedPtr<IStarhermitSigner> Signer;
	/** Optional: enables voice protocol v2's UDP transport when the relay offers it. */
	TSharedPtr<IStarhermitUdpSocketFactory> UdpSocketFactory;

	/** The WebSocket base actually used. */
	FString ResolveWebSocketBaseUrl() const;

	/** Empty when the options are usable; otherwise why not. */
	FString Validate() const;
};
