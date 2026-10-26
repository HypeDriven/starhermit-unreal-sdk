// Copyright (c) 2026 Starhermit. MIT License.
#include "Core/StarhermitSession.h"

#include "Core/StarhermitJson.h"
#include "Core/StarhermitText.h"

namespace
{
	const TCHAR* RoleClaim = TEXT("http://schemas.microsoft.com/ws/2008/06/identity/claims/role");

	TOptional<FDateTime> ReadUnixTime(const FStarhermitJsonValue& Value)
	{
		int64 Seconds;
		if (Value.TryGetInt64(Seconds)) return FStarhermitText::FromUnixSeconds(Seconds);
		return TOptional<FDateTime>();
	}

	TArray<FString> ReadStrings(const FStarhermitJsonValue& Value)
	{
		TArray<FString> Out;
		if (Value.IsString())
		{
			Out.Add(Value.AsString());
		}
		else
		{
			for (const FStarhermitJsonValue& Item : Value.GetItems())
				if (Item.IsString()) Out.Add(Item.AsString());
		}
		return Out;
	}
}

FStarhermitTokenClaims FStarhermitTokenClaims::Read(const FString& Jwt)
{
	FStarhermitTokenClaims Claims;
	TArray<FString> Parts;
	Jwt.ParseIntoArray(Parts, TEXT("."), false);
	if (Parts.Num() < 2) return Claims;

	TArray<uint8> PayloadBytes;
	if (!FStarhermitText::Base64Decode(Parts[1], PayloadBytes)) return Claims;

	FStarhermitJsonValue Payload;
	if (!FStarhermitJsonValue::ParseUtf8(PayloadBytes, Payload) || !Payload.IsObject()) return Claims;

	Claims.Subject = Payload[TEXT("sub")].AsString();
	Claims.ExpiresAt = ReadUnixTime(Payload[TEXT("exp")]);
	Claims.IssuedAt = ReadUnixTime(Payload[TEXT("iat")]);
	Claims.AuthenticationMethod = Payload[TEXT("auth_method")].AsString();
	Claims.GameScope = Payload[TEXT("game_scope")].AsString();
	Claims.Permissions = ReadStrings(Payload[TEXT("permission")]);
	const FStarhermitJsonValue& Roles = Payload[RoleClaim];
	Claims.Roles = ReadStrings(Roles.IsNullOrMissing() ? Payload[TEXT("role")] : Roles);
	return Claims;
}

FStarhermitSession::FStarhermitSession(const FString& InAccessToken, const FString& InRefreshToken, const FString& InUserId)
	: AccessToken(InAccessToken)
	, RefreshToken(InRefreshToken)
{
	const FStarhermitTokenClaims Claims = FStarhermitTokenClaims::Read(InAccessToken);
	UserId = InUserId.IsEmpty() ? Claims.Subject : InUserId;
	ExpiresAt = Claims.ExpiresAt;
	IssuedAt = Claims.IssuedAt;
	AuthenticationMethod = Claims.AuthenticationMethod;
	Permissions = Claims.Permissions;
	Roles = Claims.Roles;
}

bool FStarhermitSession::IsExpired(const FDateTime& UtcNow, double InLeewaySeconds) const
{
	if (!ExpiresAt.IsSet()) return false;
	const int64 LeewayTicks = static_cast<int64>(InLeewaySeconds * 10000000.0);
	return ExpiresAt.GetValue().GetTicks() - LeewayTicks <= UtcNow.GetTicks();
}

FString FStarhermitSession::ToString() const
{
	return FString(TEXT("FStarhermitSession(user=")) + (UserId.IsEmpty() ? FString(TEXT("unknown")) : UserId) +
		TEXT(", method=") + (AuthenticationMethod.IsEmpty() ? FString(TEXT("unknown")) : AuthenticationMethod) +
		TEXT(", expires=") + (ExpiresAt.IsSet() ? FStarhermitText::ToIso8601(ExpiresAt.GetValue()) : FString(TEXT("unknown"))) + TEXT(")");
}

// -----------------------------------------------------------------------------------------------

void FStarhermitScopedCredentials::SetLaunchToken(const FString& Slug, const FStarhermitScopedToken& Token)
{
	LaunchTokens.Add(Slug.ToLower(), Token);
}

TOptional<FStarhermitScopedToken> FStarhermitScopedCredentials::GetLaunchToken(const FString& Slug, const FDateTime& UtcNow) const
{
	const FStarhermitScopedToken* Found = LaunchTokens.Find(Slug.ToLower());
	if (!Found || Found->IsExpired(UtcNow)) return TOptional<FStarhermitScopedToken>();
	return *Found;
}

void FStarhermitScopedCredentials::ClearLaunchToken(const FString& Slug)
{
	LaunchTokens.Remove(Slug.ToLower());
}

void FStarhermitScopedCredentials::SetServerToken(const FString& Slug, const FStarhermitScopedToken& Token)
{
	ServerToken = Token;
	ServerSlug = Slug;
}

TOptional<FStarhermitScopedToken> FStarhermitScopedCredentials::GetServerToken(const FDateTime& UtcNow) const
{
	if (!ServerToken.IsSet() || ServerToken->IsExpired(UtcNow)) return TOptional<FStarhermitScopedToken>();
	return ServerToken;
}

void FStarhermitScopedCredentials::ClearServerToken()
{
	ServerToken.Reset();
	ServerSlug.Reset();
}

void FStarhermitScopedCredentials::Clear()
{
	LaunchTokens.Empty();
	ClearServerToken();
}

// -----------------------------------------------------------------------------------------------

FStarhermitSessionManager::FStarhermitSessionManager(TSharedRef<IStarhermitTokenStore> InStore, TSharedRef<IStarhermitScheduler> InScheduler, double InLeewaySeconds)
	: Store(MoveTemp(InStore))
	, Scheduler(MoveTemp(InScheduler))
	, LeewaySeconds(InLeewaySeconds)
{
}

bool FStarhermitSessionManager::LoadStored()
{
	FStarhermitStoredSession Stored;
	if (!Store->Load(Stored) || Stored.AccessToken.IsEmpty() || Stored.RefreshToken.IsEmpty()) return false;
	Session = FStarhermitSession(Stored.AccessToken, Stored.RefreshToken, Stored.UserId);
	bExpiredRaised = false;
	OnSessionChanged.Broadcast(GetCurrent());
	return true;
}

void FStarhermitSessionManager::Set(const FStarhermitSession& NewSession)
{
	FStarhermitStoredSession Stored;
	Stored.AccessToken = NewSession.GetAccessToken();
	Stored.RefreshToken = NewSession.GetRefreshToken();
	Stored.UserId = NewSession.GetUserId();
	Store->Save(Stored);
	Session = NewSession;
	bExpiredRaised = false;
	OnSessionChanged.Broadcast(GetCurrent());
}

void FStarhermitSessionManager::Clear()
{
	Session.Reset();
	Store->Clear();
	OnSessionChanged.Broadcast(nullptr);
}

void FStarhermitSessionManager::AcquireAccessToken(TFunction<void(const FString& AccessToken)> OnToken)
{
	if (!Session.IsSet())
	{
		OnToken(FString());
		return;
	}

	if (!Session->IsExpired(Scheduler->UtcNow(), LeewaySeconds))
	{
		OnToken(Session->GetAccessToken());
		return;
	}

	TWeakPtr<FStarhermitSessionManager> Weak(AsShared());
	TryRefresh(Session->GetAccessToken(), [Weak, OnToken = MoveTemp(OnToken)](bool)
	{
		// A failed transient refresh keeps the old token: the request still goes out, and its 401
		// (if it is refused) buys one more coordinated attempt.
		const TSharedPtr<FStarhermitSessionManager> Self = Weak.Pin();
		OnToken(Self.IsValid() && Self->Session.IsSet() ? Self->Session->GetAccessToken() : FString());
	});
}

void FStarhermitSessionManager::TryRefresh(const FString& SpentAccessToken, TFunction<void(bool bRefreshed)> OnDone)
{
	if (!Session.IsSet())
	{
		OnDone(false);
		return;
	}

	// Someone else already rotated past the token this caller was using: nothing to do.
	if (!SpentAccessToken.IsEmpty() &&
		!SpentAccessToken.Equals(Session->GetAccessToken(), ESearchCase::CaseSensitive) &&
		!SpentAccessToken.Equals(RefreshingFrom, ESearchCase::CaseSensitive))
	{
		OnDone(true);
		return;
	}

	Waiters.Add(MoveTemp(OnDone));
	if (bRefreshing) return;

	if (!RefreshCall)
	{
		FinishRefresh(false);
		return;
	}

	bRefreshing = true;
	RefreshingFrom = Session->GetAccessToken();
	const FString RefreshToken = Session->GetRefreshToken();
	TWeakPtr<FStarhermitSessionManager> Weak(AsShared());
	RefreshCall(RefreshToken, [Weak](const TStarhermitResult<FStarhermitSession>& Result)
	{
		const TSharedPtr<FStarhermitSessionManager> Self = Weak.Pin();
		if (!Self.IsValid()) return;
		Self->CompleteRefresh(Result);
	});
}

void FStarhermitSessionManager::CompleteRefresh(const TStarhermitResult<FStarhermitSession>& Result)
{
	if (Result.IsOk())
	{
		// Store the rotated pair before anyone resumes, so the store never holds a refresh
		// token the server has already retired.
		Set(Result.GetValue());
		FinishRefresh(true);
		return;
	}

	const FStarhermitError& Error = Result.GetError();
	const bool bDefinitive = Error.Kind == EStarhermitErrorKind::Api &&
		(Error.Status == 400 || Error.Status == 401 || Error.Status == 403 || Error.Status == 404);
	if (bDefinitive)
	{
		// The deployment refused the token itself; the session is over whatever status said so.
		EndSession();
	}
	FinishRefresh(false);
}

void FStarhermitSessionManager::FinishRefresh(bool bRefreshed)
{
	bRefreshing = false;
	RefreshingFrom.Reset();
	TArray<TFunction<void(bool)>> Pending = MoveTemp(Waiters);
	Waiters.Reset();
	for (TFunction<void(bool)>& Waiter : Pending)
		Waiter(bRefreshed);
}

void FStarhermitSessionManager::EndSession()
{
	const bool bRaise = !bExpiredRaised;
	bExpiredRaised = true;
	Session.Reset();
	Store->Clear();
	OnSessionChanged.Broadcast(nullptr);
	if (bRaise) OnSessionExpired.Broadcast();
}
