// Copyright (c) 2026 Starhermit. MIT License.
#include "Api/StarhermitGameApi.h"
#include "Api/StarhermitGameServerApi.h"

namespace
{
	FStarhermitScopedToken ToScoped(const FString& Token, int32 ExpiresInSeconds, const FDateTime& Now)
	{
		FStarhermitScopedToken Scoped;
		Scoped.Token = Token;
		if (ExpiresInSeconds > 0) Scoped.ExpiresAt = FDateTime(Now.GetTicks() + static_cast<int64>(ExpiresInSeconds) * 10000000LL);
		return Scoped;
	}
}

bool FStarhermitGameApi::HasLaunchToken() const
{
	return Rest->GetCredentials().GetLaunchToken(Slug, Rest->GetScheduler().UtcNow()).IsSet();
}

FStarhermitRequestHandle FStarhermitGameApi::MintLaunchToken(TStarhermitCallback<FStarhermitGameLaunchToken> OnComplete) const
{
	const TSharedRef<FStarhermitRestClient> Pipeline = Rest;
	const FString GameSlug = Slug;
	return AcquireLaunchToken([Pipeline, GameSlug, OnComplete](const TStarhermitResult<FStarhermitGameLaunchToken>& Result)
	{
		if (Result.IsOk() && !Result.GetValue().Token.IsEmpty())
		{
			Pipeline->GetCredentials().SetLaunchToken(GameSlug, ToScoped(Result.GetValue().Token, Result.GetValue().ExpiresInSeconds, Pipeline->GetScheduler().UtcNow()));
		}
		if (OnComplete) OnComplete(Result);
	});
}

bool FStarhermitGameServerApi::HasServerToken() const
{
	return Rest->GetCredentials().GetServerToken(Rest->GetScheduler().UtcNow()).IsSet() &&
		Rest->GetCredentials().GetServerSlug().Equals(Slug, ESearchCase::IgnoreCase);
}

FStarhermitRequestHandle FStarhermitGameServerApi::SignIn(const FString& RefreshKey, TStarhermitCallback<FStarhermitGameServerToken> OnComplete) const
{
	const TSharedRef<FStarhermitRestClient> Pipeline = Rest;
	const FString GameSlug = Slug;
	return Authenticate(RefreshKey, [Pipeline, GameSlug, OnComplete](const TStarhermitResult<FStarhermitGameServerToken>& Result)
	{
		if (Result.IsOk() && !Result.GetValue().Token.IsEmpty())
		{
			Pipeline->GetCredentials().SetServerToken(GameSlug, ToScoped(Result.GetValue().Token, Result.GetValue().ExpiresInSeconds, Pipeline->GetScheduler().UtcNow()));
		}
		if (OnComplete) OnComplete(Result);
	});
}
