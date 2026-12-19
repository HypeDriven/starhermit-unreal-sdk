// Copyright (c) 2026 Starhermit. MIT License.
#include "StarhermitClient.h"

#include "Sockets/StarhermitConnection.h"
#include "Sockets/StarhermitChatConnection.h"
#include "Sockets/StarhermitGameConnection.h"
#include "Sockets/StarhermitGameUploadConnection.h"
#include "Sockets/StarhermitRealtimeConnection.h"
#include "Sockets/StarhermitRelayConnection.h"
#include "Sockets/StarhermitVoiceConnection.h"

TSharedPtr<FStarhermitClient> FStarhermitClient::Create(const FStarhermitOptions& InOptions, FString* OutError)
{
	FStarhermitOptions Options = InOptions;
	FString Problem = Options.Validate();
	if (Problem.IsEmpty() && !Options.Transport.IsValid()) Problem = TEXT("No HTTP transport is configured.");
	if (Problem.IsEmpty() && !Options.Scheduler.IsValid()) Problem = TEXT("No scheduler is configured.");
	if (!Problem.IsEmpty())
	{
		if (OutError) *OutError = Problem;
		return nullptr;
	}
	if (!Options.TokenStore.IsValid()) Options.TokenStore = MakeShared<FStarhermitMemoryTokenStore>().ToSharedPtr();

	TSharedRef<FStarhermitSessionManager> Sessions = MakeShared<FStarhermitSessionManager>(Options.TokenStore.ToSharedRef(), Options.Scheduler.ToSharedRef(), Options.TokenRefreshLeewaySeconds);
	TSharedRef<FStarhermitScopedCredentials> Credentials = MakeShared<FStarhermitScopedCredentials>();
	TSharedRef<FStarhermitRestClient> Rest = MakeShared<FStarhermitRestClient>(Options, Sessions, Credentials);
	TSharedPtr<FStarhermitClient> Client = MakeShareable(new FStarhermitClient(Rest, Sessions, Credentials));

	// The one refresh path: POST auth/refresh, anonymous, never retried (a refresh token is single-use).
	TWeakPtr<FStarhermitRestClient> WeakRest(Rest);
	Sessions->SetRefreshCall([WeakRest](const FString& RefreshToken, FStarhermitSessionManager::FRefreshResult OnDone)
	{
		const TSharedPtr<FStarhermitRestClient> Pipeline = WeakRest.Pin();
		if (!Pipeline.IsValid())
		{
			OnDone(TStarhermitResult<FStarhermitSession>::Failure(FStarhermitError::Cancelled(TEXT("auth.refresh"))));
			return;
		}
		FStarhermitAuthApi Auth(Pipeline.ToSharedRef());
		FStarhermitRefreshTokenRequest Body;
		Body.RefreshToken = RefreshToken;
		Auth.ExchangeRefreshToken(Body, [OnDone](const TStarhermitResult<FStarhermitAuthTokens>& Result)
		{
			if (Result.IsError())
			{
				OnDone(TStarhermitResult<FStarhermitSession>::Failure(Result.GetError()));
				return;
			}
			if (Result.GetValue().AccessToken.IsEmpty() || Result.GetValue().RefreshToken.IsEmpty())
			{
				OnDone(TStarhermitResult<FStarhermitSession>::Failure(FStarhermitError::Make(EStarhermitErrorKind::Serialization, TEXT("The refresh response carried no token pair."))));
				return;
			}
			OnDone(TStarhermitResult<FStarhermitSession>::Success(FStarhermitSession(Result.GetValue().AccessToken, Result.GetValue().RefreshToken)));
		});
	});
	return Client;
}

FStarhermitClient::FStarhermitClient(TSharedRef<FStarhermitRestClient> InRest, TSharedRef<FStarhermitSessionManager> InSessions, TSharedRef<FStarhermitScopedCredentials> InCredentials)
	: FStarhermitApiSet(InRest)
	, Rest(InRest)
	, Sessions(MoveTemp(InSessions))
	, Credentials(MoveTemp(InCredentials))
{
}

FStarhermitClient::~FStarhermitClient()
{
	Shutdown();
}

bool FStarhermitClient::Initialize()
{
	return Sessions->LoadStored();
}

FStarhermitRequestHandle FStarhermitClient::SendRaw(FStarhermitRequest Request, FStarhermitApiCallback OnComplete) const
{
	return Rest->Send(MoveTemp(Request), MoveTemp(OnComplete));
}

void FStarhermitClient::SynchronizeClock(TFunction<void(const TStarhermitResult<FStarhermitServerClock>&)> OnComplete)
{
	IStarhermitScheduler& Scheduler = Rest->GetScheduler();
	const double Sent = Scheduler.NowSeconds();
	const FDateTime SentUtc = Scheduler.UtcNow();
	FStarhermitTimeGetServerTimeParams Params;
	Params.ClientTime = FStarhermitText::ToUnixMilliseconds(SentUtc);
	TWeakPtr<FStarhermitClient> Weak(AsShared());
	Time().GetServerTime(Params, [Weak, Sent, SentUtc, OnComplete](const TStarhermitResult<FStarhermitServerTime>& Result)
	{
		const TSharedPtr<FStarhermitClient> Self = Weak.Pin();
		if (!Self.IsValid()) return;
		if (Result.IsError())
		{
			if (OnComplete) OnComplete(TStarhermitResult<FStarhermitServerClock>::Failure(Result.GetError()));
			return;
		}
		const double Received = Self->Rest->GetScheduler().NowSeconds();
		const double RoundTrip = Received - Sent;
		// The reading is credited with half the round trip: the server read its clock somewhere in
		// between, and the midpoint is the unbiased guess.
		const double LocalAtReadingMs = FStarhermitText::ToUnixMilliseconds(SentUtc) + RoundTrip * 500.0;
		Self->Clock.bSynchronized = true;
		Self->Clock.RoundTripSeconds = RoundTrip;
		Self->Clock.OffsetSeconds = (static_cast<double>(Result.GetValue().ServerTime) - LocalAtReadingMs) / 1000.0;
		Self->Clock.MeasuredAt = Received;
		if (OnComplete) OnComplete(TStarhermitResult<FStarhermitServerClock>::Success(Self->Clock, Result.GetInfo()));
	});
}

FDateTime FStarhermitClient::GetServerNow() const
{
	const FDateTime Local = Rest->GetScheduler().UtcNow();
	return FDateTime(Local.GetTicks() + static_cast<int64>(Clock.OffsetSeconds * 10000000.0));
}

TSharedRef<IStarhermitWebSocketFactory> FStarhermitClient::GetSocketFactory() const
{
	checkf(Rest->GetOptions().WebSocketFactory.IsValid(), TEXT("No WebSocket factory is configured."));
	return Rest->GetOptions().WebSocketFactory.ToSharedRef();
}

void FStarhermitClient::TrackConnection(const TSharedRef<FStarhermitConnection>& Connection)
{
	Connections.RemoveAll([](const TWeakPtr<FStarhermitConnection>& Weak) { return !Weak.IsValid(); });
	Connections.Add(TWeakPtr<FStarhermitConnection>(Connection));
}

TSharedRef<FStarhermitChatConnection> FStarhermitClient::CreateChatConnection()
{
	TSharedRef<FStarhermitChatConnection> Connection = MakeShared<FStarhermitChatConnection>(Rest, GetSocketFactory());
	TrackConnection(Connection);
	return Connection;
}

TSharedRef<FStarhermitVoiceConnection> FStarhermitClient::CreateVoiceConnection(const FString& RoomId, EStarhermitVoiceProtocol Protocol)
{
	TSharedRef<FStarhermitVoiceConnection> Connection = MakeShared<FStarhermitVoiceConnection>(Rest, GetSocketFactory(), RoomId, Protocol);
	TrackConnection(Connection);
	return Connection;
}

TSharedRef<FStarhermitVoiceConnection> FStarhermitClient::CreateVoiceConnection(const FString& RoomId)
{
	return CreateVoiceConnection(RoomId, EStarhermitVoiceProtocol::V2);
}

TSharedRef<FStarhermitGameConnection> FStarhermitClient::CreateGameConnection(const FString& SessionId, bool bUseLaunchToken, const FString& GameSlug, const FString& Build, int32 MaxMessageBytes)
{
	const FString Slug = GameSlug.IsEmpty() ? GetOptions().GameSlug : GameSlug;
	TSharedRef<FStarhermitGameConnection> Connection = MakeShared<FStarhermitGameConnection>(Rest, GetSocketFactory(), SessionId, bUseLaunchToken, Slug, Build, MaxMessageBytes);
	TrackConnection(Connection);
	return Connection;
}

TSharedRef<FStarhermitRealtimeConnection> FStarhermitClient::CreateRealtimeConnection(const FString& RoomId, bool bUseLaunchToken, const FString& GameSlug, bool bAddressedFrames)
{
	const FString Slug = GameSlug.IsEmpty() ? GetOptions().GameSlug : GameSlug;
	TSharedRef<FStarhermitRealtimeConnection> Connection = MakeShared<FStarhermitRealtimeConnection>(Rest, GetSocketFactory(), RoomId, bUseLaunchToken, Slug, bAddressedFrames);
	TrackConnection(Connection);
	return Connection;
}

TSharedRef<FStarhermitRelayConnection> FStarhermitClient::CreateRelayConnection(const FString& SessionId, const FString& TitleId, bool bUseLaunchToken, const FString& GameSlug)
{
	const FString Slug = GameSlug.IsEmpty() ? GetOptions().GameSlug : GameSlug;
	TSharedRef<FStarhermitRelayConnection> Connection = MakeShared<FStarhermitRelayConnection>(Rest, GetSocketFactory(), SessionId, TitleId, bUseLaunchToken, Slug);
	TrackConnection(Connection);
	return Connection;
}

TSharedRef<FStarhermitGameUploadConnection> FStarhermitClient::CreateGameUploadConnection(const FStarhermitGameUploadTarget& Target)
{
	TSharedRef<FStarhermitGameUploadConnection> Connection = MakeShared<FStarhermitGameUploadConnection>(Rest, GetSocketFactory(), Target);
	TrackConnection(Connection);
	return Connection;
}

void FStarhermitClient::Shutdown()
{
	for (const TWeakPtr<FStarhermitConnection>& Weak : Connections)
		if (const TSharedPtr<FStarhermitConnection> Connection = Weak.Pin()) Connection->Close();
	Connections.Reset();
	Rest->CancelAll();
}

FStarhermitClientDiagnostics FStarhermitClient::GetDiagnostics() const
{
	FStarhermitClientDiagnostics Diagnostics;
	const FStarhermitSession* Session = Sessions->GetCurrent();
	Diagnostics.bSignedIn = Session != nullptr;
	if (Session)
	{
		Diagnostics.UserId = Session->GetUserId();
		Diagnostics.TokenExpiresAt = Session->GetExpiresAt();
	}
	Diagnostics.Rest = Rest->GetDiagnostics();
	for (const TWeakPtr<FStarhermitConnection>& Weak : Connections)
		if (const TSharedPtr<FStarhermitConnection> Connection = Weak.Pin()) Diagnostics.Connections.Add(Connection->GetDiagnostics());
	Diagnostics.Clock = Clock;
	return Diagnostics;
}
