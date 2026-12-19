// Copyright (c) 2026 Starhermit. MIT License.
#pragma once

#include "CoreMinimal.h"
#include "Core/StarhermitJson.h"
#include "Generated/StarhermitModels.h"
#include "Sockets/StarhermitConnection.h"

DECLARE_MULTICAST_DELEGATE_OneParam(FOnStarhermitChatMessage, const FStarhermitChatMessage&);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnStarhermitChatConversation, const FStarhermitChatConversation&);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnStarhermitChatParticipantRemoved, const FStarhermitChatParticipantRemovedEvent&);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnStarhermitChatConversationRead, const FStarhermitChatConversationReadEvent&);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnStarhermitChatInvite, const FStarhermitChatInvite&);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnStarhermitChatGameInvite, const FStarhermitGamePendingInvite&);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnStarhermitGuildInvite, const FStarhermitGuildInvite&);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnStarhermitGuildMembership, const FStarhermitGuildMembershipEvent&);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnStarhermitGuildChanged, const FString& /* GuildId */);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnStarhermitCrewUpdated, const FString& /* CrewId */);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnStarhermitCrewBillingStopped, const FStarhermitCrewBillingStoppedEvent&);
DECLARE_MULTICAST_DELEGATE(FOnStarhermitChatResynchronize);
/** Type, then the whole frame ({"type":...,"payload":...}) exactly as received. */
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnStarhermitChatUnknownFrame, const FString& /* Type */, const FStarhermitJsonValue& /* Frame */);

/**
 * The live chat and notification socket, ws/v1/chat (account credential, no query).
 *
 * Every server frame is {"type": <event>, "payload": <object>} with camelCase members
 * (ChatService.BroadcastEvent, InviteNotificationService, GuildService, CrewService). The socket is push-only: the server
 * reads nothing a client sends except the close handshake, so this class has no send methods -
 * conversations are changed through FStarhermitChatApi over REST.
 *
 * The socket is a delivery channel, not the record. Pushes made while it was down are not replayed,
 * so after a reconnect OnResynchronize asks the game to refetch (unread counts, the open
 * conversation's latest page). De-duplicate by the server's message id when combining both.
 *
 * Single-threaded: use from the game thread; every event is raised there.
 */
class STARHERMIT_API FStarhermitChatConnection : public FStarhermitConnection
{
public:
	/** @param InRest The client whose session authenticates the socket. @param InFactory Opens the socket. */
	FStarhermitChatConnection(TSharedRef<FStarhermitRestClient> InRest, TSharedRef<IStarhermitWebSocketFactory> InFactory);

	/** new_message: a message was posted, including system notes (system_rename/leave/remove). */
	FOnStarhermitChatMessage OnMessageReceived;
	/** message_updated: a message was edited. */
	FOnStarhermitChatMessage OnMessageUpdated;
	/** message_deleted: a message was deleted; the payload is the tombstone (bIsDeleted, no content). */
	FOnStarhermitChatMessage OnMessageDeleted;
	/** conversation_created: the caller is a member of a new conversation. */
	FOnStarhermitChatConversation OnConversationCreated;
	/** conversation_renamed: a group conversation was renamed (a system note follows as new_message). */
	FOnStarhermitChatConversation OnConversationRenamed;
	/** participants_added: members joined, were added, or accepted an invite. Carries the whole conversation. */
	FOnStarhermitChatConversation OnParticipantsAdded;
	/** participant_removed: a member left or was removed (the departing member receives it too). */
	FOnStarhermitChatParticipantRemoved OnParticipantRemoved;
	/** conversation_read: the caller marked a conversation read, possibly on another device. */
	FOnStarhermitChatConversationRead OnConversationRead;
	/** chat_invite: someone invited the caller into a group conversation. */
	FOnStarhermitChatInvite OnChatInviteReceived;
	/** chat_invite_responded: an invite the caller sent was accepted or declined. */
	FOnStarhermitChatInvite OnChatInviteResponded;
	/** game_invite: a game-session or realtime-room invite (the same shape GET /me/game-invites lists). */
	FOnStarhermitChatGameInvite OnGameInviteReceived;
	/** guild_invite: someone invited the caller into a guild. */
	FOnStarhermitGuildInvite OnGuildInviteReceived;
	/** guild_member_joined: someone joined the caller's guild. */
	FOnStarhermitGuildMembership OnGuildMemberJoined;
	/** guild_member_left: someone left or was removed (that player receives it too). */
	FOnStarhermitGuildMembership OnGuildMemberLeft;
	/** guild_updated: the guild's name, tag, logo, a role or its owner changed; refetch it. */
	FOnStarhermitGuildChanged OnGuildUpdated;
	/** guild_deleted: the caller's guild is gone. */
	FOnStarhermitGuildChanged OnGuildDeleted;
	/** crew_updated: one of the caller's AI Crew members changed, possibly on another device; refetch it. */
	FOnStarhermitCrewUpdated OnCrewUpdated;
	/** crew_billing_stopped: a hosted crew member stopped because the caller ran out of Plucks. */
	FOnStarhermitCrewBillingStopped OnCrewBillingStopped;
	/** Raised after a reconnect: pushes sent while the socket was down are lost, so refetch over REST. */
	FOnStarhermitChatResynchronize OnResynchronize;
	/** Any frame type this SDK version does not know, preserved so a newer deployment's events are not lost. */
	FOnStarhermitChatUnknownFrame OnUnknownFrame;

protected:
	virtual FString GetPath() const override;
	virtual void HandleText(const FString& Text) override;
	virtual void OnOpened(bool bReconnect) override;
};
