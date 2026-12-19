// Copyright (c) 2026 Starhermit. MIT License.
#pragma once

#include "CoreMinimal.h"
#include "Core/StarhermitJson.h"
#include "Generated/StarhermitModels.h"
#include "Sockets/StarhermitConnection.h"

/** The room's live roster: the "roster" frame, sent on every connect and every room change. */
struct STARHERMIT_API FStarhermitRealtimeRoster
{
	/** The room. (wire: `roomId`) */
	FString RoomId;
	/** Lobby, Open, Playing or Closed. (wire: `status`) */
	FString Status;
	/** The bound game session once the match started; empty otherwise. (wire: `gameSessionId`) */
	FString GameSessionId;
	/** Seated participants (those who left are not listed). (wire: `participants`) */
	TArray<FStarhermitRealtimeParticipant> Participants;
};

/** The match result the host submitted: the "result" frame, after which the room closes. */
struct STARHERMIT_API FStarhermitRealtimeResult
{
	/** The room. (wire: `roomId`) */
	FString RoomId;
	/** One score per team, clamped by the server. (wire: `teamScores`) */
	TArray<int32> TeamScores;
	/** Game-defined result metadata, or null. (wire: `metadata`) */
	FStarhermitJsonValue Metadata;
};

/**
 * A control frame another participant sent ("event", "chat" or "ready"). The server re-tags it with
 * the sender's participant id in "from" (a client-supplied "from" is discarded); every other member
 * is the sender's own, untouched.
 */
struct STARHERMIT_API FStarhermitRealtimeControlFrame
{
	/** "event", "chat" or "ready". */
	FString Type;
	/** The sender's participant id, stamped by the server. */
	FString From;
	/** The whole frame as received. */
	FStarhermitJsonValue Frame;
};

/** A hosted AI Crew member's action: the "agent-act" frame. Check it as any player's input. */
struct STARHERMIT_API FStarhermitRealtimeAgentAction
{
	/** The crew member acting. (wire: `crewId`) */
	FString CrewId;
	/** Answer with SendAgentResult under this id. (wire: `call`) */
	FString Call;
	/** One of the tools the seat published. (wire: `tool`) */
	FString Tool;
	/** The tool's arguments. (wire: `args`) */
	FStarhermitJsonValue Args;
};

DECLARE_MULTICAST_DELEGATE_OneParam(FOnStarhermitRealtimeAlly, const FStarhermitRealtimeAlly&);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnStarhermitRealtimeAgentSeat, const FString& /* CrewId */, const FString& /* ParticipantId */);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnStarhermitRealtimeAgentAct, const FStarhermitRealtimeAgentAction&);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnStarhermitRealtimeAgentLeave, const FString& /* CrewId */, const FString& /* Reason */);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnStarhermitRealtimeBinary, const FString& /* SenderParticipantId */, const TArray<uint8>& /* Payload */);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnStarhermitRealtimeRoster, const FStarhermitRealtimeRoster&);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnStarhermitRealtimePresence, const FString& /* UserId */, bool /* bOnline */);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnStarhermitRealtimeResult, const FStarhermitRealtimeResult&);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnStarhermitRealtimeControl, const FStarhermitRealtimeControlFrame&);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnStarhermitRealtimeReady, const FString& /* FromParticipantId */, bool /* bReady */);
DECLARE_MULTICAST_DELEGATE(FOnStarhermitRealtimeReconnected);
/** Type (empty when the frame had none), then the whole frame exactly as received. */
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnStarhermitRealtimeUnknownFrame, const FString& /* Type */, const FStarhermitJsonValue& /* Frame */);

/**
 * The realtime-room socket, ws/v1/realtime?roomId=... (participants only; a launch token only for a
 * room of its own game).
 *
 * Binary: the server routes by role - a host's frame reaches everyone else, a guest's reaches the
 * host only - and prefixes each delivered frame with the sender's 16-byte participant id in .NET
 * Guid byte layout. OnBinaryReceived gets the id as a canonical GUID string and the payload with
 * the prefix removed. Send raw payloads; the server adds the prefix.
 *
 * Text: the server sends "roster" (on every connect and room change), "presence" and "result", and
 * forwards other participants' control frames ("event" from the host; "chat" and "ready" from
 * anyone) to everyone but the sender. A guest that sends "event", or anything other than those
 * types, is closed with 1008, which stops reconnection - as do the rate limits (30 binary frames/s
 * with a 2x burst; 10 guest control frames/min) and a newer connection superseding this one.
 * Server-side size caps (defaults 8 KB binary, 4 KB text) close with 1009.
 *
 * Addressed frames (bInAddressedFrames, ?proto=2) let the host name who receives a frame. On such a
 * socket every binary frame the host sends must carry a target header, so a host sends binary with
 * SendHostPayload and never SendPayload; a guest keeps using SendPayload. Receiving is unchanged, and
 * nobody learns who else a frame went to. The host itself still sees everything.
 *
 * Hosted AI Crew: the SendAgent* methods and OnAgent* events are the owner's game and the platform
 * talking about the owner's own crew members seated in this room; they are never relayed.
 *
 * Membership may change while the socket is down. The server pushes a fresh roster as the first
 * frame of every connection, so a reconnect needs no REST refetch; OnReconnected marks the moment.
 * After "result", or a roster whose status is Closed, the room is over and reconnection stops.
 */
class STARHERMIT_API FStarhermitRealtimeConnection : public FStarhermitConnection
{
public:
	/** Bytes in the server's sender prefix on every inbound binary frame. */
	static constexpr int32 SenderPrefixBytes = 16;
	/** Most participants one addressed frame may name. */
	static constexpr int32 MaxRecipients = 100;

	/**
	 * @param InRest The client whose credentials authenticate the socket.
	 * @param InFactory Opens the socket.
	 * @param InRoomId The room to attach to.
	 * @param bInUseLaunchToken Connect with the launch token for InGameSlug instead of the account.
	 * @param InGameSlug The game whose launch token to use; empty uses the options' GameSlug.
	 * @param bInAddressedFrames Open with ?proto=2, so a host can address frames to chosen participants.
	 */
	FStarhermitRealtimeConnection(TSharedRef<FStarhermitRestClient> InRest, TSharedRef<IStarhermitWebSocketFactory> InFactory,
		const FString& InRoomId, bool bInUseLaunchToken = false, const FString& InGameSlug = FString(), bool bInAddressedFrames = false);

	/** The room this connection attaches to. */
	const FString& GetRoomId() const { return RoomId; }

	/** Sends a binary payload into the room, bytes untouched. Not for the host of an addressed-frames socket: use SendHostPayload. */
	bool SendPayload(const TArray<uint8>& Payload, FStarhermitError* OutError = nullptr);

	/**
	 * Host of an addressed-frames socket: sends a binary payload to the named participants, or to
	 * everyone when Recipients is empty. Refused locally for more than MaxRecipients, for an id that is
	 * not a GUID, or on a socket opened without addressed frames.
	 */
	bool SendHostPayload(const TArray<uint8>& Payload, const TArray<FString>& Recipients = TArray<FString>(), FStarhermitError* OutError = nullptr);

	/** Host of an addressed-frames socket: SendEvent to the named participants only. An empty list reaches nobody. */
	bool SendEventTo(const TArray<FString>& Recipients, const FStarhermitJsonValue& Members, FStarhermitError* OutError = nullptr);

	/** Host of an addressed-frames socket: SendChat to the named participants only. An empty list reaches nobody. */
	bool SendChatTo(const TArray<FString>& Recipients, const FStarhermitJsonValue& Members, FStarhermitError* OutError = nullptr);

	/** Asks the platform to seat the local player's hosted AI Crew here (at most Max), or to dismiss them. */
	bool SendAgentAvailable(bool bAvailable, int32 Max = 1, FStarhermitError* OutError = nullptr);

	/** Publishes what a seated crew member can do: an array of {name, description, parameters}, at most 32 tools and 32 KB. */
	bool SendAgentTools(const FString& CrewId, const FStarhermitJsonValue& Tools, FStarhermitError* OutError = nullptr);

	/** Sends what a crew member sees: state of at most 16 KB and a summary of at most 2,000 characters. The newest wins. */
	bool SendAgentObservation(const FString& CrewId, int64 Sequence, const FStarhermitJsonValue& State, const FString& Summary, FStarhermitError* OutError = nullptr);

	/** Answers an OnAgentAction: whether the game accepted it, and why not. */
	bool SendAgentResult(const FString& CrewId, const FString& Call, bool bAccepted, const FString& Message = FString(), FStarhermitError* OutError = nullptr);

	/** Sends {"type":"chat",...Members}. Members must be an object (or missing); "type" and "from" in it are dropped. */
	bool SendChat(const FStarhermitJsonValue& Members, FStarhermitError* OutError = nullptr);

	/** Sends {"type":"ready","ready":bReady}. */
	bool SendReady(bool bReady, FStarhermitError* OutError = nullptr);

	/** Sends {"type":"event",...Members}. Host only: a guest is closed for a policy violation. */
	bool SendEvent(const FStarhermitJsonValue& Members, FStarhermitError* OutError = nullptr);

	/** A binary frame from another participant, with the sender the server attributed it to. */
	FOnStarhermitRealtimeBinary OnBinaryReceived;
	/** "roster": the seated participants and room status. */
	FOnStarhermitRealtimeRoster OnRoster;
	/** "presence": a participant's socket connected or disconnected. */
	FOnStarhermitRealtimePresence OnPresenceChanged;
	/** "result": the host submitted the result; the server closes the room's sockets next. */
	FOnStarhermitRealtimeResult OnResult;
	/** "event" from the host. */
	FOnStarhermitRealtimeControl OnEvent;
	/** "chat" from a participant. */
	FOnStarhermitRealtimeControl OnChat;
	/** "ready" from a participant, as the frame itself (its "ready" member is decoded into OnReadyChanged). */
	FOnStarhermitRealtimeControl OnReadyFrame;
	/** "ready", decoded: the sender and its "ready" member (false when absent). */
	FOnStarhermitRealtimeReady OnReadyChanged;
	/** "ally-joined": a player dropped in beside a guild mate (after the roster that seats them). */
	FOnStarhermitRealtimeAlly OnAllyJoined;
	/** "ally-left": that player left. */
	FOnStarhermitRealtimeAlly OnAllyLeft;
	/** "agent-seat": a hosted crew member of the local player took a seat; publish its tools. */
	FOnStarhermitRealtimeAgentSeat OnAgentSeated;
	/** "agent-act": a hosted crew member acts. */
	FOnStarhermitRealtimeAgentAct OnAgentAction;
	/** "agent-leave": a hosted crew member stopped (dismissed, ended, balance or owner_left). */
	FOnStarhermitRealtimeAgentLeave OnAgentLeft;
	/** Raised after a reconnect handshake; the roster that follows is current. */
	FOnStarhermitRealtimeReconnected OnReconnected;
	/** Any text frame this SDK version does not know, preserved whole. */
	FOnStarhermitRealtimeUnknownFrame OnUnknownFrame;

protected:
	virtual FString GetPath() const override;
	virtual EStarhermitCredential GetCredential() const override;
	virtual FString GetGameSlug() const override;
	virtual void BuildQuery(TArray<TPair<FString, FString>>& Query) const override;
	virtual void HandleText(const FString& Text) override;
	virtual void HandleBinary(const TArray<uint8>& Bytes) override;
	virtual void OnOpened(bool bReconnect) override;

private:
	bool SendControl(const TCHAR* Type, const FStarhermitJsonValue& Members, FStarhermitError* OutError, const TArray<FString>* Recipients = nullptr);
	bool CheckRecipients(const TArray<FString>& Recipients, FStarhermitError* OutError) const;

	FString RoomId;
	FString GameSlug;
	bool bUseLaunchToken = false;
	bool bAddressedFrames = false;
};
