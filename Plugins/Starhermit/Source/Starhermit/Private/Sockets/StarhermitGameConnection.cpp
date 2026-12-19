// Copyright (c) 2026 Starhermit. MIT License.
#include "Sockets/StarhermitGameConnection.h"

#include "Core/StarhermitText.h"

FStarhermitGameConnection::FStarhermitGameConnection(TSharedRef<FStarhermitRestClient> InRest, TSharedRef<IStarhermitWebSocketFactory> InFactory,
	const FString& InSessionId, bool bInUseLaunchToken, const FString& InGameSlug, const FString& InBuild, int32 InMaxMessageBytes)
	: FStarhermitConnection(MoveTemp(InRest), MoveTemp(InFactory), TEXT("games"))
	, SessionId(InSessionId)
	, GameSlug(InGameSlug)
	, Build(InBuild)
	, MaxMessageBytes(InMaxMessageBytes)
	, bUseLaunchToken(bInUseLaunchToken)
{
}

FString FStarhermitGameConnection::GetPath() const
{
	return TEXT("games");
}

EStarhermitCredential FStarhermitGameConnection::GetCredential() const
{
	return bUseLaunchToken ? EStarhermitCredential::Launch : EStarhermitCredential::Account;
}

FString FStarhermitGameConnection::GetGameSlug() const
{
	return GameSlug;
}

void FStarhermitGameConnection::BuildQuery(TArray<TPair<FString, FString>>& Query) const
{
	Query.Emplace(FString(TEXT("sessionId")), SessionId);
	if (!Build.IsEmpty()) Query.Emplace(FString(TEXT("build")), Build);
	if (MaxMessageBytes > 0) Query.Emplace(FString(TEXT("maxMessage")), FStarhermitText::FromInt64(MaxMessageBytes));
}

void FStarhermitGameConnection::OnOpened(bool bReconnect)
{
	if (bReconnect) OnReconnected.Broadcast();
}

bool FStarhermitGameConnection::SendCommand(const FStarhermitJsonValue& Data, FStarhermitError* OutError)
{
	if (Data.IsMissing())
	{
		FStarhermitError Error = FStarhermitError::Make(EStarhermitErrorKind::Protocol, TEXT("A game command needs a data value."));
		Error.OperationId = TEXT("games.send");
		if (OutError) *OutError = Error;
		return false;
	}
	FStarhermitJsonWriter Writer;
	Writer.BeginObject();
	Writer.Key(TEXT("type")).Value(TEXT("cmd"));
	Writer.Key(TEXT("data")).Value(Data);
	Writer.EndObject();
	return SendText(Writer.Take(), OutError);
}

bool FStarhermitGameConnection::SendRealtimeInput(const FStarhermitJsonValue& Input, FStarhermitError* OutError)
{
	if (!Input.IsObject())
	{
		FStarhermitError Error = FStarhermitError::Make(EStarhermitErrorKind::Protocol, TEXT("A realtime input must be a JSON object."));
		Error.OperationId = TEXT("games.send");
		if (OutError) *OutError = Error;
		return false;
	}
	FStarhermitJsonWriter Writer;
	Writer.BeginObject();
	Writer.Key(TEXT("type")).Value(TEXT("cmd"));
	Writer.Key(TEXT("data")).BeginObject();
	// The server buffers only frames marked exactly like this; anything else runs as a durable command.
	Writer.Key(TEXT("type")).Value(TEXT("input"));
	Writer.Key(TEXT("realtime")).Value(true);
	for (const FStarhermitJsonValue::FMember& Member : Input.GetMembers())
	{
		if (Member.Key.Equals(TEXT("type"), ESearchCase::CaseSensitive) || Member.Key.Equals(TEXT("realtime"), ESearchCase::CaseSensitive)) continue;
		Writer.Key(Member.Key).Value(Member.Value);
	}
	Writer.EndObject();
	Writer.EndObject();
	return SendText(Writer.Take(), OutError);
}

void FStarhermitGameConnection::HandleText(const FString& Text)
{
	FStarhermitJsonValue Frame;
	FString Type;
	if (!FStarhermitJsonValue::Parse(Text, Frame) || !Frame.IsObject() || !Frame[TEXT("type")].TryGetString(Type))
	{
		FStarhermitError Error = FStarhermitError::Make(EStarhermitErrorKind::Serialization, TEXT("The games socket received a frame that is not a typed JSON object."));
		Error.OperationId = TEXT("games.receive");
		ReportError(Error);
		return;
	}

	auto Is = [&Type](const TCHAR* Name) { return Type.Equals(FString(Name), ESearchCase::CaseSensitive); };

	if (Is(TEXT("game")))
	{
		OnGameFrame.Broadcast(Frame[TEXT("data")]);
	}
	else if (Is(TEXT("achievement")))
	{
		const FStarhermitJsonValue& Data = Frame[TEXT("data")];
		FStarhermitGameAchievementUnlock Unlock;
		StarhermitReadJson(Data[TEXT("key")], Unlock.Key);
		StarhermitReadJson(Data[TEXT("name")], Unlock.Name);
		StarhermitReadJson(Data[TEXT("description")], Unlock.Description);
		StarhermitReadJson(Data[TEXT("icon")], Unlock.Icon);
		StarhermitReadJson(Data[TEXT("points")], Unlock.Points);
		StarhermitReadJson(Data[TEXT("unlockedAt")], Unlock.UnlockedAt);
		OnAchievementUnlocked.Broadcast(Unlock);
	}
	else if (Is(TEXT("presence")))
	{
		OnPresenceChanged.Broadcast(Frame[TEXT("userId")].AsString(), Frame[TEXT("online")].AsBool());
	}
	else if (Is(TEXT("error")))
	{
		if (Frame[TEXT("code")].AsString().Equals(TEXT("frame_too_large"), ESearchCase::CaseSensitive))
			OnFrameTooLarge.Broadcast(Frame[TEXT("bytes")].AsInt64(), Frame[TEXT("limit")].AsInt64());
		OnServerError.Broadcast(Frame[TEXT("error")].AsString(TEXT("The game server refused the frame.")));
	}
	else if (Is(TEXT("membership")))
	{
		FStarhermitGameMembershipChange Change;
		StarhermitReadJson(Frame[TEXT("sessionId")], Change.SessionId);
		StarhermitReadJson(Frame[TEXT("change")], Change.Change);
		StarhermitReadJson(Frame[TEXT("userId")], Change.UserId);
		StarhermitReadJson(Frame[TEXT("name")], Change.Name);
		StarhermitReadJson(Frame[TEXT("team")], Change.Team);
		StarhermitReadJson(Frame[TEXT("slot")], Change.Slot);
		OnMembershipChanged.Broadcast(Change);
	}
	else if (Is(TEXT("resumed")))
	{
		OnSessionResumed.Broadcast(Frame[TEXT("sessionId")].AsString(), Frame[TEXT("lostMs")].AsInt64());
	}
	else if (Is(TEXT("paused")) || Is(TEXT("abandoned")))
	{
		FStarhermitGameSessionNotice Notice;
		StarhermitReadJson(Frame[TEXT("sessionId")], Notice.SessionId);
		StarhermitReadJson(Frame[TEXT("reason")], Notice.Reason);
		if (Is(TEXT("abandoned")))
		{
			// The match is over: a reconnect would only be refused with 410.
			bAutoReconnect = false;
			OnSessionAbandoned.Broadcast(Notice);
		}
		else
		{
			OnSessionPaused.Broadcast(Notice);
		}
	}
	else
	{
		OnUnknownFrame.Broadcast(Type, Frame);
	}
}
