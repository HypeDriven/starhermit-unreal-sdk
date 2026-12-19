// Copyright (c) 2026 Starhermit. MIT License.
#include "Sockets/StarhermitChatConnection.h"

FStarhermitChatConnection::FStarhermitChatConnection(TSharedRef<FStarhermitRestClient> InRest, TSharedRef<IStarhermitWebSocketFactory> InFactory)
	: FStarhermitConnection(MoveTemp(InRest), MoveTemp(InFactory), TEXT("chat"))
{
}

FString FStarhermitChatConnection::GetPath() const
{
	return TEXT("chat");
}

void FStarhermitChatConnection::OnOpened(bool bReconnect)
{
	if (bReconnect) OnResynchronize.Broadcast();
}

void FStarhermitChatConnection::HandleText(const FString& Text)
{
	FStarhermitJsonValue Frame;
	FString Type;
	if (!FStarhermitJsonValue::Parse(Text, Frame) || !Frame.IsObject() || !Frame[TEXT("type")].TryGetString(Type))
	{
		FStarhermitError Error = FStarhermitError::Make(EStarhermitErrorKind::Serialization, TEXT("The chat socket received a frame that is not a typed JSON object."));
		Error.OperationId = TEXT("chat.receive");
		ReportError(Error);
		return;
	}

	const FStarhermitJsonValue& Payload = Frame[TEXT("payload")];
	if (Type.Equals(TEXT("new_message"), ESearchCase::CaseSensitive) || Type.Equals(TEXT("message_updated"), ESearchCase::CaseSensitive) ||
		Type.Equals(TEXT("message_deleted"), ESearchCase::CaseSensitive))
	{
		FStarhermitChatMessage Message;
		StarhermitReadJson(Payload, Message);
		if (Type.Equals(TEXT("new_message"), ESearchCase::CaseSensitive)) OnMessageReceived.Broadcast(Message);
		else if (Type.Equals(TEXT("message_updated"), ESearchCase::CaseSensitive)) OnMessageUpdated.Broadcast(Message);
		else OnMessageDeleted.Broadcast(Message);
		return;
	}
	if (Type.Equals(TEXT("conversation_created"), ESearchCase::CaseSensitive) || Type.Equals(TEXT("conversation_renamed"), ESearchCase::CaseSensitive) ||
		Type.Equals(TEXT("participants_added"), ESearchCase::CaseSensitive))
	{
		FStarhermitChatConversation Conversation;
		StarhermitReadJson(Payload, Conversation);
		if (Type.Equals(TEXT("conversation_created"), ESearchCase::CaseSensitive)) OnConversationCreated.Broadcast(Conversation);
		else if (Type.Equals(TEXT("conversation_renamed"), ESearchCase::CaseSensitive)) OnConversationRenamed.Broadcast(Conversation);
		else OnParticipantsAdded.Broadcast(Conversation);
		return;
	}
	if (Type.Equals(TEXT("participant_removed"), ESearchCase::CaseSensitive))
	{
		FStarhermitChatParticipantRemovedEvent Event;
		StarhermitReadJson(Payload, Event);
		OnParticipantRemoved.Broadcast(Event);
		return;
	}
	if (Type.Equals(TEXT("conversation_read"), ESearchCase::CaseSensitive))
	{
		FStarhermitChatConversationReadEvent Event;
		StarhermitReadJson(Payload, Event);
		OnConversationRead.Broadcast(Event);
		return;
	}
	if (Type.Equals(TEXT("chat_invite"), ESearchCase::CaseSensitive) || Type.Equals(TEXT("chat_invite_responded"), ESearchCase::CaseSensitive))
	{
		FStarhermitChatInvite Invite;
		StarhermitReadJson(Payload, Invite);
		if (Type.Equals(TEXT("chat_invite"), ESearchCase::CaseSensitive)) OnChatInviteReceived.Broadcast(Invite);
		else OnChatInviteResponded.Broadcast(Invite);
		return;
	}
	if (Type.Equals(TEXT("game_invite"), ESearchCase::CaseSensitive))
	{
		FStarhermitGamePendingInvite Invite;
		StarhermitReadJson(Payload, Invite);
		OnGameInviteReceived.Broadcast(Invite);
		return;
	}
	if (Type.Equals(TEXT("guild_invite"), ESearchCase::CaseSensitive))
	{
		FStarhermitGuildInvite Invite;
		StarhermitReadJson(Payload, Invite);
		OnGuildInviteReceived.Broadcast(Invite);
		return;
	}
	if (Type.Equals(TEXT("guild_member_joined"), ESearchCase::CaseSensitive) || Type.Equals(TEXT("guild_member_left"), ESearchCase::CaseSensitive))
	{
		FStarhermitGuildMembershipEvent Event;
		StarhermitReadJson(Payload, Event);
		if (Type.Equals(TEXT("guild_member_joined"), ESearchCase::CaseSensitive)) OnGuildMemberJoined.Broadcast(Event);
		else OnGuildMemberLeft.Broadcast(Event);
		return;
	}
	if (Type.Equals(TEXT("guild_updated"), ESearchCase::CaseSensitive) || Type.Equals(TEXT("guild_deleted"), ESearchCase::CaseSensitive))
	{
		const FString GuildId = Payload[TEXT("guildId")].AsString();
		if (Type.Equals(TEXT("guild_updated"), ESearchCase::CaseSensitive)) OnGuildUpdated.Broadcast(GuildId);
		else OnGuildDeleted.Broadcast(GuildId);
		return;
	}
	if (Type.Equals(TEXT("crew_updated"), ESearchCase::CaseSensitive))
	{
		OnCrewUpdated.Broadcast(Payload[TEXT("crewId")].AsString());
		return;
	}
	if (Type.Equals(TEXT("crew_billing_stopped"), ESearchCase::CaseSensitive))
	{
		FStarhermitCrewBillingStoppedEvent Event;
		StarhermitReadJson(Payload, Event);
		OnCrewBillingStopped.Broadcast(Event);
		return;
	}
	OnUnknownFrame.Broadcast(Type, Frame);
}
