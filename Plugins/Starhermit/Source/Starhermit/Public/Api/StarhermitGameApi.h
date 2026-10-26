// Copyright (c) 2026 Starhermit. MIT License.
#pragma once

#include "CoreMinimal.h"
#include "Generated/StarhermitGameApi.h"

/**
 * One game's client, plus launch-token handling on top of the generated operations.
 *
 * Two credentials reach a game's routes. The account session can do everything the player can do; a
 * launch token is game-scoped - the backend fences it to this game's own routes, which is what makes
 * it safe to hand to a game build. WithLaunchToken() returns a client that sends the launch token
 * instead of the session, and the fence, not the SDK, decides what that client may call. Minting a
 * launch token never replaces the account session; both are held, separately.
 */
class STARHERMIT_API FStarhermitGameApi : public FStarhermitGameApiBase
{
public:
	FStarhermitGameApi(TSharedRef<FStarhermitRestClient> InRest, const FString& InSlug, EStarhermitCredential InCredential = EStarhermitCredential::Account)
		: FStarhermitGameApiBase(MoveTemp(InRest), InSlug, InCredential)
	{
	}

	/** A client for the same game that authorises with its launch token. */
	FStarhermitGameApi WithLaunchToken() const { return FStarhermitGameApi(Rest, Slug, EStarhermitCredential::Launch); }

	/** True when this client authorises with the launch token. */
	bool IsLaunchScoped() const { return Credential == EStarhermitCredential::Launch; }

	/** Whether an unexpired launch token for this game is held. */
	bool HasLaunchToken() const;

	/**
	 * Mints a launch token (AcquireLaunchToken) and stores it in the scoped-credential store, where
	 * launch-scoped clients and sockets find it. A launch-scoped client renews its own token this way
	 * until the renewal chain's ceiling, which answers 403: sign in again then.
	 */
	FStarhermitRequestHandle MintLaunchToken(TStarhermitCallback<FStarhermitGameLaunchToken> OnComplete = nullptr) const;
};
