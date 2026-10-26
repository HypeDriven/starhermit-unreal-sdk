// Copyright (c) 2026 Starhermit. MIT License.
#include "Sockets/StarhermitRealtimeConnection.h"

#include "Core/StarhermitText.h"

FStarhermitRealtimeConnection::FStarhermitRealtimeConnection(TSharedRef<FStarhermitRestClient> InRest, TSharedRef<IStarhermitWebSocketFactory> InFactory,
	const FString& InRoomId, bool bInUseLaunchToken, const FString& InGameSlug)
	: FStarhermitConnection(MoveTemp(InRest), MoveTemp(InFactory), TEXT("realtime"))
	, RoomId(InRoomId)
	, GameSlug(InGameSlug)
	, bUseLaunchToken(bInUseLaunchToken)
{
}

FString FStarhermitRealtimeConnection::GetPath() const
{
	return TEXT("realtime");
}

EStarhermitCredential FStarhermitRealtimeConnection::GetCredential() const
{
	return bUseLaunchToken ? EStarhermitCredential::Launch : EStarhermitCredential::Account;
}

FString FStarhermitRealtimeConnection::GetGameSlug() const
{
	return GameSlug;
}

void FStarhermitRealtimeConnection::BuildQuery(TArray<TPair<FString, FString>>& Query) const
{
	Query.Emplace(FString(TEXT("roomId")), RoomId);
}

void FStarhermitRealtimeConnection::OnOpened(bool bReconnect)
{
	if (bReconnect) OnReconnected.Broadcast();
}

bool FStarhermitRealtimeConnection::SendPayload(const TArray<uint8>& Payload, FStarhermitError* OutError)
{
	return SendBinary(Payload, OutError);
}

bool FStarhermitRealtimeConnection::SendChat(const FStarhermitJsonValue& Members, FStarhermitError* OutError)
{
	return SendControl(TEXT("chat"), Members, OutError);
}

bool FStarhermitRealtimeConnection::SendEvent(const FStarhermitJsonValue& Members, FStarhermitError* OutError)
{
	return SendControl(TEXT("event"), Members, OutError);
}

bool FStarhermitRealtimeConnection::SendReady(bool bReady, FStarhermitError* OutError)
{
	TArray<FStarhermitJsonValue::FMember> Members;
	Members.Emplace(FString(TEXT("ready")), FStarhermitJsonValue::MakeBool(bReady));
	return SendControl(TEXT("ready"), FStarhermitJsonValue::MakeObject(MoveTemp(Members)), OutError);
}

bool FStarhermitRealtimeConnection::SendControl(const TCHAR* Type, const FStarhermitJsonValue& Members, FStarhermitError* OutError)
{
	if (!Members.IsMissing() && !Members.IsNull() && !Members.IsObject())
	{
		FStarhermitError Error = FStarhermitError::Make(EStarhermitErrorKind::Protocol, TEXT("A realtime control frame's members must be a JSON object."));
		Error.OperationId = TEXT("realtime.send");
		if (OutError) *OutError = Error;
		return false;
	}
	FStarhermitJsonWriter Writer;
	Writer.BeginObject();
	Writer.Key(TEXT("type")).Value(Type);
	for (const FStarhermitJsonValue::FMember& Member : Members.GetMembers())
	{
		// The server stamps "from" itself and discards any a client sets.
		if (Member.Key.Equals(TEXT("type"), ESearchCase::CaseSensitive) || Member.Key.Equals(TEXT("from"), ESearchCase::CaseSensitive)) continue;
		Writer.Key(Member.Key).Value(Member.Value);
	}
	Writer.EndObject();
	return SendText(Writer.Take(), OutError);
}

void FStarhermitRealtimeConnection::HandleBinary(const TArray<uint8>& Bytes)
{
	if (Bytes.Num() < SenderPrefixBytes)
	{
		FStarhermitError Error = FStarhermitError::Make(EStarhermitErrorKind::Serialization, TEXT("The realtime socket received a binary frame shorter than its sender prefix."));
		Error.OperationId = TEXT("realtime.receive");
		ReportError(Error);
		return;
	}
	const FString Sender = FStarhermitText::GuidFromDotNetBytes(Bytes.GetData());
	const TArray<uint8> Payload(Bytes.GetData() + SenderPrefixBytes, Bytes.Num() - SenderPrefixBytes);
	OnBinaryReceived.Broadcast(Sender, Payload);
}

void FStarhermitRealtimeConnection::HandleText(const FString& Text)
{
	FStarhermitJsonValue Frame;
	if (!FStarhermitJsonValue::Parse(Text, Frame) || !Frame.IsObject())
	{
		FStarhermitError Error = FStarhermitError::Make(EStarhermitErrorKind::Serialization, TEXT("The realtime socket received a frame that is not a JSON object."));
		Error.OperationId = TEXT("realtime.receive");
		ReportError(Error);
		return;
	}
	const FString Type = Frame[TEXT("type")].AsString();
	auto Is = [&Type](const TCHAR* Name) { return Type.Equals(FString(Name), ESearchCase::CaseSensitive); };

	if (Is(TEXT("roster")))
	{
		FStarhermitRealtimeRoster Roster;
		StarhermitReadJson(Frame[TEXT("roomId")], Roster.RoomId);
		StarhermitReadJson(Frame[TEXT("status")], Roster.Status);
		StarhermitReadJson(Frame[TEXT("gameSessionId")], Roster.GameSessionId);
		StarhermitReadJson(Frame[TEXT("participants")], Roster.Participants);
		// A closed room accepts no one: reconnecting would only be refused.
		if (Roster.Status.Equals(TEXT("Closed"), ESearchCase::IgnoreCase)) bAutoReconnect = false;
		OnRoster.Broadcast(Roster);
	}
	else if (Is(TEXT("presence")))
	{
		OnPresenceChanged.Broadcast(Frame[TEXT("userId")].AsString(), Frame[TEXT("online")].AsBool());
	}
	else if (Is(TEXT("result")))
	{
		FStarhermitRealtimeResult Result;
		StarhermitReadJson(Frame[TEXT("roomId")], Result.RoomId);
		StarhermitReadJson(Frame[TEXT("teamScores")], Result.TeamScores);
		Result.Metadata = Frame[TEXT("metadata")];
		// The server closes every socket of the room (1000) right after this frame.
		bAutoReconnect = false;
		OnResult.Broadcast(Result);
	}
	else if (Is(TEXT("event")) || Is(TEXT("chat")) || Is(TEXT("ready")))
	{
		FStarhermitRealtimeControlFrame Control;
		Control.Type = Type;
		Control.From = Frame[TEXT("from")].AsString();
		Control.Frame = Frame;
		if (Is(TEXT("event"))) OnEvent.Broadcast(Control);
		else if (Is(TEXT("chat"))) OnChat.Broadcast(Control);
		else
		{
			OnReadyFrame.Broadcast(Control);
			OnReadyChanged.Broadcast(Control.From, Frame[TEXT("ready")].AsBool());
		}
	}
	else
	{
		OnUnknownFrame.Broadcast(Type, Frame);
	}
}
