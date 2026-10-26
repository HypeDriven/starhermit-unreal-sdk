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
 * Membership may change while the socket is down. The server pushes a fresh roster as the first
 * frame of every connection, so a reconnect needs no REST refetch; OnReconnected marks the moment.
 * After "result", or a roster whose status is Closed, the room is over and reconnection stops.
 */
class STARHERMIT_API FStarhermitRealtimeConnection : public FStarhermitConnection
{
public:
	/** Bytes in the server's sender prefix on every inbound binary frame. */
	static constexpr int32 SenderPrefixBytes = 16;

	/**
	 * @param InRest The client whose credentials authenticate the socket.
	 * @param InFactory Opens the socket.
	 * @param InRoomId The room to attach to.
	 * @param bInUseLaunchToken Connect with the launch token for InGameSlug instead of the account.
	 * @param InGameSlug The game whose launch token to use; empty uses the options' GameSlug.
	 */
	FStarhermitRealtimeConnection(TSharedRef<FStarhermitRestClient> InRest, TSharedRef<IStarhermitWebSocketFactory> InFactory,
		const FString& InRoomId, bool bInUseLaunchToken = false, const FString& InGameSlug = FString());

	/** The room this connection attaches to. */
	const FString& GetRoomId() const { return RoomId; }

	/** Sends a binary payload into the room, bytes untouched. */
	bool SendPayload(const TArray<uint8>& Payload, FStarhermitError* OutError = nullptr);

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
	bool SendControl(const TCHAR* Type, const FStarhermitJsonValue& Members, FStarhermitError* OutError);

	FString RoomId;
	FString GameSlug;
	bool bUseLaunchToken = false;
};
