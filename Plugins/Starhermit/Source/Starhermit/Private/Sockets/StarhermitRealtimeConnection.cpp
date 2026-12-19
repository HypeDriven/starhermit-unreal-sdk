// Copyright (c) 2026 Starhermit. MIT License.
#include "Sockets/StarhermitRealtimeConnection.h"

#include "Core/StarhermitText.h"

FStarhermitRealtimeConnection::FStarhermitRealtimeConnection(TSharedRef<FStarhermitRestClient> InRest, TSharedRef<IStarhermitWebSocketFactory> InFactory,
	const FString& InRoomId, bool bInUseLaunchToken, const FString& InGameSlug, bool bInAddressedFrames)
	: FStarhermitConnection(MoveTemp(InRest), MoveTemp(InFactory), TEXT("realtime"))
	, RoomId(InRoomId)
	, GameSlug(InGameSlug)
	, bUseLaunchToken(bInUseLaunchToken)
	, bAddressedFrames(bInAddressedFrames)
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
	if (bAddressedFrames) Query.Emplace(FString(TEXT("proto")), FString(TEXT("2")));
}

void FStarhermitRealtimeConnection::OnOpened(bool bReconnect)
{
	if (bReconnect) OnReconnected.Broadcast();
}

bool FStarhermitRealtimeConnection::SendPayload(const TArray<uint8>& Payload, FStarhermitError* OutError)
{
	return SendBinary(Payload, OutError);
}

bool FStarhermitRealtimeConnection::CheckRecipients(const TArray<FString>& Recipients, FStarhermitError* OutError) const
{
	// The server closes the host's socket on a malformed address, so refuse it here instead.
	const TCHAR* Problem = nullptr;
	if (!bAddressedFrames) Problem = TEXT("This realtime socket was opened without addressed frames.");
	else if (Recipients.Num() > MaxRecipients) Problem = TEXT("An addressed frame names at most 100 participants.");
	else
	{
		for (const FString& Id : Recipients)
			if (!FStarhermitText::IsGuid(Id)) Problem = TEXT("An addressed frame's recipients must be participant ids.");
	}
	if (!Problem) return true;
	FStarhermitError Error = FStarhermitError::Make(EStarhermitErrorKind::Protocol, Problem);
	Error.OperationId = TEXT("realtime.send");
	if (OutError) *OutError = Error;
	return false;
}

bool FStarhermitRealtimeConnection::SendHostPayload(const TArray<uint8>& Payload, const TArray<FString>& Recipients, FStarhermitError* OutError)
{
	if (!CheckRecipients(Recipients, OutError)) return false;
	// [count][count x 16-byte participant id][payload]; a count of 0 is everyone.
	TArray<uint8> Framed;
	Framed.Reserve(1 + 16 * Recipients.Num() + Payload.Num());
	Framed.Add(static_cast<uint8>(Recipients.Num()));
	for (const FString& Id : Recipients)
	{
		uint8 Guid[16];
		FStarhermitText::GuidToDotNetBytes(Id, Guid);
		Framed.Append(Guid, 16);
	}
	Framed.Append(Payload);
	return SendBinary(Framed, OutError);
}

bool FStarhermitRealtimeConnection::SendEventTo(const TArray<FString>& Recipients, const FStarhermitJsonValue& Members, FStarhermitError* OutError)
{
	return CheckRecipients(Recipients, OutError) && SendControl(TEXT("event"), Members, OutError, &Recipients);
}

bool FStarhermitRealtimeConnection::SendChatTo(const TArray<FString>& Recipients, const FStarhermitJsonValue& Members, FStarhermitError* OutError)
{
	return CheckRecipients(Recipients, OutError) && SendControl(TEXT("chat"), Members, OutError, &Recipients);
}

bool FStarhermitRealtimeConnection::SendAgentAvailable(bool bAvailable, int32 Max, FStarhermitError* OutError)
{
	FStarhermitJsonWriter Writer;
	Writer.BeginObject();
	Writer.Key(TEXT("type")).Value(TEXT("agent-available"));
	Writer.Key(TEXT("available")).Value(bAvailable);
	Writer.Key(TEXT("roomId")).Value(RoomId);
	Writer.Key(TEXT("max")).Value(Max);
	Writer.EndObject();
	return SendText(Writer.Take(), OutError);
}

bool FStarhermitRealtimeConnection::SendAgentTools(const FString& CrewId, const FStarhermitJsonValue& Tools, FStarhermitError* OutError)
{
	if (!Tools.IsArray())
	{
		FStarhermitError Error = FStarhermitError::Make(EStarhermitErrorKind::Protocol, TEXT("A crew member's tools must be a JSON array."));
		Error.OperationId = TEXT("realtime.send");
		if (OutError) *OutError = Error;
		return false;
	}
	FStarhermitJsonWriter Writer;
	Writer.BeginObject();
	Writer.Key(TEXT("type")).Value(TEXT("agent-tools"));
	Writer.Key(TEXT("crewId")).Value(CrewId);
	Writer.Key(TEXT("tools")).Value(Tools);
	Writer.EndObject();
	return SendText(Writer.Take(), OutError);
}

bool FStarhermitRealtimeConnection::SendAgentObservation(const FString& CrewId, int64 Sequence, const FStarhermitJsonValue& State, const FString& Summary, FStarhermitError* OutError)
{
	FStarhermitJsonWriter Writer;
	Writer.BeginObject();
	Writer.Key(TEXT("type")).Value(TEXT("agent-observation"));
	Writer.Key(TEXT("crewId")).Value(CrewId);
	Writer.Key(TEXT("seq")).Value(Sequence);
	if (!State.IsMissing()) Writer.Key(TEXT("state")).Value(State);
	Writer.Key(TEXT("summary")).Value(Summary);
	Writer.EndObject();
	return SendText(Writer.Take(), OutError);
}

bool FStarhermitRealtimeConnection::SendAgentResult(const FString& CrewId, const FString& Call, bool bAccepted, const FString& Message, FStarhermitError* OutError)
{
	FStarhermitJsonWriter Writer;
	Writer.BeginObject();
	Writer.Key(TEXT("type")).Value(TEXT("agent-result"));
	Writer.Key(TEXT("crewId")).Value(CrewId);
	Writer.Key(TEXT("call")).Value(Call);
	Writer.Key(TEXT("ok")).Value(bAccepted);
	Writer.Key(TEXT("message")).Value(Message);
	Writer.EndObject();
	return SendText(Writer.Take(), OutError);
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

bool FStarhermitRealtimeConnection::SendControl(const TCHAR* Type, const FStarhermitJsonValue& Members, FStarhermitError* OutError, const TArray<FString>* Recipients)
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
	if (Recipients)
	{
		Writer.Key(TEXT("to")).BeginArray();
		for (const FString& Id : *Recipients) Writer.Value(Id);
		Writer.EndArray();
	}
	for (const FStarhermitJsonValue::FMember& Member : Members.GetMembers())
	{
		if (Recipients && Member.Key.Equals(TEXT("to"), ESearchCase::CaseSensitive)) continue;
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
	else if (Is(TEXT("ally-joined")) || Is(TEXT("ally-left")))
	{
		FStarhermitRealtimeAlly Ally;
		StarhermitReadJson(Frame, Ally);
		if (Is(TEXT("ally-joined"))) OnAllyJoined.Broadcast(Ally);
		else OnAllyLeft.Broadcast(Ally);
	}
	else if (Is(TEXT("agent-seat")))
	{
		OnAgentSeated.Broadcast(Frame[TEXT("crewId")].AsString(), Frame[TEXT("participantId")].AsString());
	}
	else if (Is(TEXT("agent-act")))
	{
		FStarhermitRealtimeAgentAction Action;
		StarhermitReadJson(Frame[TEXT("crewId")], Action.CrewId);
		StarhermitReadJson(Frame[TEXT("call")], Action.Call);
		StarhermitReadJson(Frame[TEXT("tool")], Action.Tool);
		Action.Args = Frame[TEXT("args")];
		OnAgentAction.Broadcast(Action);
	}
	else if (Is(TEXT("agent-leave")))
	{
		OnAgentLeft.Broadcast(Frame[TEXT("crewId")].AsString(), Frame[TEXT("reason")].AsString());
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
