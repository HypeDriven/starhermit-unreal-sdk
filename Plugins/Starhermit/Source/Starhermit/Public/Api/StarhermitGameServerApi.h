// Copyright (c) 2026 Starhermit. MIT License.
#pragma once

#include "CoreMinimal.h"
#include "Generated/StarhermitGameServerApi.h"

/**
 * A dedicated server's client, plus server-token handling on top of the generated operations. The
 * server token lives in the scoped-credential store, never with an account session, and is fenced by
 * the backend to this game's /server/ routes.
 */
class STARHERMIT_API FStarhermitGameServerApi : public FStarhermitGameServerApiBase
{
public:
	FStarhermitGameServerApi(TSharedRef<FStarhermitRestClient> InRest, const FString& InSlug)
		: FStarhermitGameServerApiBase(MoveTemp(InRest), InSlug)
	{
	}

	/**
	 * Exchanges the deployment's refresh key (sent as X-Starhermit-Refresh-Key, redacted from every
	 * log) for a server token and stores it for this game. The key itself is never stored.
	 */
	FStarhermitRequestHandle SignIn(const FString& RefreshKey, TStarhermitCallback<FStarhermitGameServerToken> OnComplete = nullptr) const;

	bool HasServerToken() const;
};
