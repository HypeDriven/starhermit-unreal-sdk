// Copyright (c) 2026 Starhermit. MIT License.
#pragma once

#include "CoreMinimal.h"
#include "Core/StarhermitPlatform.h"
#include "Core/StarhermitTypes.h"

/**
 * The signed-in account: a rotating token pair plus what the access token says about itself. The
 * claims are read without verifying the token - they serve local expiry checks only, never
 * authorization. Neither token appears in ToString().
 */
class STARHERMIT_API FStarhermitSession
{
public:
	FStarhermitSession() = default;
	FStarhermitSession(const FString& InAccessToken, const FString& InRefreshToken, const FString& InUserId = FString());

	const FString& GetAccessToken() const { return AccessToken; }
	const FString& GetRefreshToken() const { return RefreshToken; }
	/** The account id: the token's "sub" claim unless the API named it explicitly. */
	const FString& GetUserId() const { return UserId; }
	const TOptional<FDateTime>& GetExpiresAt() const { return ExpiresAt; }
	const TOptional<FDateTime>& GetIssuedAt() const { return IssuedAt; }
	/** "public_key", "oauth", ... */
	const FString& GetAuthenticationMethod() const { return AuthenticationMethod; }
	const TArray<FString>& GetPermissions() const { return Permissions; }
	const TArray<FString>& GetRoles() const { return Roles; }

	bool IsValid() const { return !AccessToken.IsEmpty(); }

	/** True when the access token expires within Leeway of Now. A token with no exp never expires. */
	bool IsExpired(const FDateTime& UtcNow, double LeewaySeconds) const;

	FString ToString() const;

private:
	FString AccessToken;
	FString RefreshToken;
	FString UserId;
	TOptional<FDateTime> ExpiresAt;
	TOptional<FDateTime> IssuedAt;
	FString AuthenticationMethod;
	TArray<FString> Permissions;
	TArray<FString> Roles;
};

/** Claims read from a JWT payload, unverified. */
struct STARHERMIT_API FStarhermitTokenClaims
{
	FString Subject;
	TOptional<FDateTime> ExpiresAt;
	TOptional<FDateTime> IssuedAt;
	FString AuthenticationMethod;
	FString GameScope;
	TArray<FString> Permissions;
	TArray<FString> Roles;

	static FStarhermitTokenClaims Read(const FString& Jwt);
};

/** A game-scoped launch token or a dedicated-server token, with its expiry. */
struct STARHERMIT_API FStarhermitScopedToken
{
	FString Token;
	TOptional<FDateTime> ExpiresAt;

	bool IsExpired(const FDateTime& UtcNow) const { return ExpiresAt.IsSet() && ExpiresAt.GetValue() <= UtcNow; }
};

/**
 * Launch tokens (per game slug) and the dedicated-server token, kept apart from the account
 * session: none of the three substitutes for another.
 */
class STARHERMIT_API FStarhermitScopedCredentials
{
public:
	void SetLaunchToken(const FString& Slug, const FStarhermitScopedToken& Token);
	/** The unexpired launch token for Slug, if any. */
	TOptional<FStarhermitScopedToken> GetLaunchToken(const FString& Slug, const FDateTime& UtcNow) const;
	void ClearLaunchToken(const FString& Slug);

	void SetServerToken(const FString& Slug, const FStarhermitScopedToken& Token);
	TOptional<FStarhermitScopedToken> GetServerToken(const FDateTime& UtcNow) const;
	const FString& GetServerSlug() const { return ServerSlug; }
	void ClearServerToken();

	void Clear();

private:
	TMap<FString, FStarhermitScopedToken> LaunchTokens;
	TOptional<FStarhermitScopedToken> ServerToken;
	FString ServerSlug;
};

DECLARE_MULTICAST_DELEGATE_OneParam(FOnStarhermitSessionChanged, const FStarhermitSession* /* null when signed out */);
DECLARE_MULTICAST_DELEGATE(FOnStarhermitSessionExpired);

/**
 * Holds the account session and coordinates its refresh: one refresh at a time, every concurrent
 * caller waits for that one, and the rotated pair is stored before any of them resumes. A
 * definitive refusal ends the session and raises OnSessionExpired once; a network failure keeps it.
 */
class STARHERMIT_API FStarhermitSessionManager : public TSharedFromThis<FStarhermitSessionManager>
{
public:
	using FRefreshResult = TFunction<void(const TStarhermitResult<FStarhermitSession>&)>;
	/** Exchanges a refresh token for a new pair. Supplied by the client (POST auth/refresh). */
	using FRefreshCall = TFunction<void(const FString& RefreshToken, FRefreshResult OnDone)>;

	FStarhermitSessionManager(TSharedRef<IStarhermitTokenStore> InStore, TSharedRef<IStarhermitScheduler> InScheduler, double InLeewaySeconds);

	void SetRefreshCall(FRefreshCall InCall) { RefreshCall = MoveTemp(InCall); }

	/** Loads a stored session, if the store has one. Does not refresh it. */
	bool LoadStored();

	const FStarhermitSession* GetCurrent() const { return Session.IsSet() ? &Session.GetValue() : nullptr; }
	bool IsSignedIn() const { return Session.IsSet(); }

	/** Adopts a session (after sign-in) and persists it. */
	void Set(const FStarhermitSession& NewSession);

	/** Forgets the session locally and in the store. */
	void Clear();

	/**
	 * Calls back with a usable access token, refreshing first when the current one is (nearly)
	 * expired. Calls back with an empty string when nobody is signed in or the session just ended.
	 */
	void AcquireAccessToken(TFunction<void(const FString& AccessToken)> OnToken);

	/**
	 * Refreshes because SpentAccessToken was refused. When another caller already rotated past that
	 * token, succeeds at once without a second refresh.
	 */
	void TryRefresh(const FString& SpentAccessToken, TFunction<void(bool bRefreshed)> OnDone);

	bool IsRefreshing() const { return bRefreshing; }

	FOnStarhermitSessionChanged OnSessionChanged;
	FOnStarhermitSessionExpired OnSessionExpired;

private:
	void CompleteRefresh(const TStarhermitResult<FStarhermitSession>& Result);
	void FinishRefresh(bool bRefreshed);
	void EndSession();

	TSharedRef<IStarhermitTokenStore> Store;
	TSharedRef<IStarhermitScheduler> Scheduler;
	double LeewaySeconds;
	FRefreshCall RefreshCall;

	TOptional<FStarhermitSession> Session;
	bool bRefreshing = false;
	FString RefreshingFrom;
	bool bExpiredRaised = false;
	TArray<TFunction<void(bool)>> Waiters;
};
