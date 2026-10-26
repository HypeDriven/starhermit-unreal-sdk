// Copyright (c) 2026 Starhermit. MIT License.
#include "Sockets/StarhermitRelayConnection.h"

#include "Generated/StarhermitRelayApi.h"

FStarhermitRelayConnection::FStarhermitRelayConnection(TSharedRef<FStarhermitRestClient> InRest, TSharedRef<IStarhermitWebSocketFactory> InFactory,
	const FString& InSessionId, const FString& InTitleId, bool bInUseLaunchToken, const FString& InGameSlug)
	: FStarhermitConnection(InRest, MoveTemp(InFactory), TEXT("relay"))
	, RestRef(InRest)
	, SessionId(InSessionId)
	, TitleId(InTitleId)
	, GameSlug(InGameSlug)
	, bUseLaunchToken(bInUseLaunchToken)
{
}

FStarhermitRelayConnection::~FStarhermitRelayConnection()
{
	JoinRequest.Cancel();
}

FString FStarhermitRelayConnection::GetPath() const
{
	return TEXT("relay");
}

EStarhermitCredential FStarhermitRelayConnection::GetCredential() const
{
	return bUseLaunchToken ? EStarhermitCredential::Launch : EStarhermitCredential::Account;
}

FString FStarhermitRelayConnection::GetGameSlug() const
{
	return GameSlug;
}

void FStarhermitRelayConnection::BuildQuery(TArray<TPair<FString, FString>>& Query) const
{
	Query.Emplace(FString(TEXT("sessionId")), SessionId);
	Query.Emplace(FString(TEXT("titleId")), TitleId);
}

bool FStarhermitRelayConnection::SendPayload(const TArray<uint8>& Payload, FStarhermitError* OutError)
{
	return SendBinary(Payload, OutError);
}

void FStarhermitRelayConnection::HandleBinary(const TArray<uint8>& Bytes)
{
	OnPayloadReceived.Broadcast(Bytes);
}

void FStarhermitRelayConnection::HandleText(const FString& Text)
{
	// The relay defines no text frames. Whatever arrives is surfaced rather than guessed at.
	FStarhermitJsonValue Frame;
	FString Type;
	if (FStarhermitJsonValue::Parse(Text, Frame) && Frame.IsObject()) Frame[TEXT("type")].TryGetString(Type);
	else Frame = FStarhermitJsonValue::MakeString(Text);
	OnUnknownFrame.Broadcast(Type, Frame);
}

void FStarhermitRelayConnection::OnOpened(bool bReconnect)
{
	if (bReconnect) OnRejoined.Broadcast();
}

void FStarhermitRelayConnection::Rejoin(TFunction<void(const FStarhermitError*)> OnDone)
{
	JoinRequest.Cancel();
	const FString Slug = GameSlug.IsEmpty() ? RestRef->GetOptions().GameSlug : GameSlug;
	const FStarhermitRelayApi Relay(RestRef, GetCredential(), bUseLaunchToken ? Slug : FString());
	TWeakPtr<FStarhermitConnection> Weak(AsShared());
	JoinRequest = Relay.JoinSession(SessionId, [Weak, OnDone = MoveTemp(OnDone)](const TStarhermitResult<FStarhermitRelaySession>& Result)
	{
		if (!Weak.Pin().IsValid()) return;
		OnDone(Result.IsError() ? &Result.GetError() : nullptr);
	});
}

void FStarhermitRelayConnection::JoinAndConnect(FConnectCallback OnDone)
{
	TWeakPtr<FStarhermitConnection> Weak(AsShared());
	Rejoin([Weak, OnDone](const FStarhermitError* Error)
	{
		const TSharedPtr<FStarhermitConnection> Pinned = Weak.Pin();
		if (!Pinned.IsValid()) return;
		if (Error && !Error->IsConflict())
		{
			if (OnDone) OnDone(TStarhermitResult<FStarhermitNoContent>::Failure(*Error));
			return;
		}
		Pinned->Connect(OnDone);
	});
}

bool FStarhermitRelayConnection::GetReconnectDelay(int32 Attempt, double& OutSeconds)
{
	if (!FStarhermitConnection::GetReconnectDelay(Attempt, OutSeconds)) return false;

	// The server took this player off the roster when the socket ended, and the handshake is refused
	// until they are back on it. Rejoin now, during the backoff, so the attempt finds the seat restored.
	// An attempt that outruns the rejoin simply fails and the next one (after its own rejoin) succeeds.
	TWeakPtr<FStarhermitConnection> Weak(AsShared());
	Rejoin([Weak](const FStarhermitError* Error)
	{
		const TSharedPtr<FStarhermitConnection> Pinned = Weak.Pin();
		if (!Pinned.IsValid() || !Error) return;
		const bool bFinal = Error->IsForbidden() || Error->IsNotFound() || Error->IsApi(503) || Error->IsUnauthorized();
		if (!bFinal) return; // 409 (already joined, or full for now) and transient failures: let the attempt run
		FStarhermitRelayConnection* Self = static_cast<FStarhermitRelayConnection*>(Pinned.Get());
		Self->Log(EStarhermitLogLevel::Warning, TEXT("The relay refused the rejoin; the relay socket stops reconnecting."));
		Self->Close();
		Self->OnRejoinFailed.Broadcast(*Error);
		Self->ReportError(*Error);
	});
	return true;
}
