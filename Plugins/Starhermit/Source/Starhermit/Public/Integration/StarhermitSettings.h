// Copyright (c) 2026 Starhermit. MIT License.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"

#include "StarhermitSettings.generated.h"

/** Log verbosity of the SDK, mirrored for the settings UI. */
UENUM()
enum class EStarhermitSettingsLogLevel : uint8
{
	Verbose,
	Info,
	Warning,
	Error,
	None
};

/**
 * Project Settings > Plugins > Starhermit. Non-secret defaults only: addresses, the game's slug and
 * timeouts. Tokens, refresh tokens, private keys and deployment keys never belong in a config file,
 * an asset or a packaged build.
 */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Starhermit"))
class STARHERMIT_API UStarhermitSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UStarhermitSettings();

	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }

	/** REST base address, ending in /api/v1/. */
	UPROPERTY(Config, EditAnywhere, Category = "Endpoint")
	FString ApiBaseUrl;

	/** WebSocket base address, ending in /ws/v1/. Empty derives it from the REST address. */
	UPROPERTY(Config, EditAnywhere, Category = "Endpoint")
	FString WebSocketBaseUrl;

	/** The slug of the game this project is, used where an operation needs one and none is given. */
	UPROPERTY(Config, EditAnywhere, Category = "Game")
	FString GameSlug;

	UPROPERTY(Config, EditAnywhere, Category = "Requests", meta = (ClampMin = "1.0"))
	float RequestTimeoutSeconds = 30.f;

	UPROPERTY(Config, EditAnywhere, Category = "Requests", meta = (ClampMin = "1.0"))
	float ConnectTimeoutSeconds = 15.f;

	/** Total attempts for an idempotent request that fails transiently (1 disables retries). */
	UPROPERTY(Config, EditAnywhere, Category = "Requests", meta = (ClampMin = "1", ClampMax = "10"))
	int32 MaxAttempts = 3;

	UPROPERTY(Config, EditAnywhere, Category = "Diagnostics")
	EStarhermitSettingsLogLevel LogLevel = EStarhermitSettingsLogLevel::Warning;

	/**
	 * Permits http:// and ws:// for a development endpoint. Shipping builds refuse it: the subsystem
	 * ignores this flag when UE_BUILD_SHIPPING is set. It never disables certificate validation.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Development")
	bool bAllowInsecureTransport = false;

	/** Offer voice protocol v2's UDP transport when the relay supports it. */
	UPROPERTY(Config, EditAnywhere, Category = "Voice")
	bool bEnableVoiceUdp = true;
};
