// Copyright (c) 2026 Starhermit. MIT License.
#pragma once

#include "CoreMinimal.h"
#include "Core/StarhermitTypes.h"
#include "Subsystems/GameInstanceSubsystem.h"

#include "StarhermitSubsystem.generated.h"

class FStarhermitClient;
struct FStarhermitOptions;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnStarhermitSignedInChanged, bool, bSignedIn);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnStarhermitSessionExpiredBP);

/**
 * Owns the game instance's Starhermit client: built from UStarhermitSettings with the engine adapters
 * (FHttpModule, WebSockets, FTSTicker, UE_LOG, ISocketSubsystem), initialised on start, shut down
 * with the game instance. C++ uses GetClient() for the whole typed API; Blueprints use the functions
 * here and the async nodes in StarhermitAsyncActions.h.
 *
 * The token store is in-memory by default: the session ends with the process. Supply a platform
 * store (keychain, console save system) with Reconfigure before signing in to keep it.
 */
UCLASS()
class STARHERMIT_API UStarhermitSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** The subsystem of the game instance WorldContextObject belongs to. */
	static UStarhermitSubsystem* Get(const UObject* WorldContextObject);

	/** The client; null only when the settings are unusable (see the log). */
	TSharedPtr<FStarhermitClient> GetClient() const { return Client; }

	/**
	 * Rebuilds the client with adjusted options - a platform token store, a signer for public-key
	 * sign-in, a telemetry sink. In-flight requests of the old client are cancelled.
	 */
	void Reconfigure(TFunctionRef<void(FStarhermitOptions&)> Configure);

	UFUNCTION(BlueprintPure, Category = "Starhermit")
	bool IsSignedIn() const;

	UFUNCTION(BlueprintPure, Category = "Starhermit")
	FStarhermitSessionInfo GetSessionInfo() const;

	/** The URL to open in a browser for OAuth sign-in (provider "google", "github", ...). */
	UFUNCTION(BlueprintCallable, Category = "Starhermit|Auth")
	FString BuildOAuthAuthorizeUrl(const FString& Provider, const FString& ClientName);

	/** Completes OAuth sign-in from the URL the browser was redirected to. */
	UFUNCTION(BlueprintCallable, Category = "Starhermit|Auth")
	bool CompleteOAuthRedirect(const FString& RedirectUrl, FStarhermitSessionInfo& OutSession, FStarhermitError& OutError);

	/** Revokes the session server-side (best effort) and forgets it locally. */
	UFUNCTION(BlueprintCallable, Category = "Starhermit|Auth")
	void SignOut();

	/** Raised when an account signs in or out (including a session ending on its own). */
	UPROPERTY(BlueprintAssignable, Category = "Starhermit|Auth")
	FOnStarhermitSignedInChanged OnSignedInChanged;

	/** Raised once when the server refused to refresh the session: the player must sign in again. */
	UPROPERTY(BlueprintAssignable, Category = "Starhermit|Auth")
	FOnStarhermitSessionExpiredBP OnSessionExpired;

private:
	void Build(TFunctionRef<void(FStarhermitOptions&)> Configure);

	TSharedPtr<FStarhermitClient> Client;
	TSharedPtr<FStarhermitOptions> CurrentOptions;
};
