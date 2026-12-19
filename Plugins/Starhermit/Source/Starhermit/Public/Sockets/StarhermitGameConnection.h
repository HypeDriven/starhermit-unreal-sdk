// Copyright (c) 2026 Starhermit. MIT License.
#pragma once

#include "CoreMinimal.h"
#include "Core/StarhermitJson.h"
#include "Sockets/StarhermitConnection.h"

/** An achievement the game granted during play: the "achievement" frame's data. */
struct STARHERMIT_API FStarhermitGameAchievementUnlock
{
	/** Definition key. (wire: `key`) */
	FString Key;
	/** Display name. (wire: `name`) */
	FString Name;
	/** Description. (wire: `description`) */
	FString Description;
	/** Icon URL; empty when the achievement has none. (wire: `icon`) */
	FString Icon;
	/** Points awarded. (wire: `points`) */
	int32 Points = 0;
	/** When it was unlocked. (wire: `unlockedAt`) */
	FDateTime UnlockedAt;
};

/** A player joined or left the running session: the "membership" frame. */
struct STARHERMIT_API FStarhermitGameMembershipChange
{
	/** The session. (wire: `sessionId`) */
	FString SessionId;
	/** "joined" or "left". (wire: `change`) */
	FString Change;
	/** The player. (wire: `userId`) */
	FString UserId;
	/** The player's display name. (wire: `name`) */
	FString Name;
	/** Room team, for a room-bound session. (wire: `team`) */
	TOptional<int32> Team;
	/** Room seat within the team, for a room-bound session. (wire: `slot`) */
	TOptional<int32> Slot;
};

/** A platform notice about the session itself: "paused" or "abandoned". */
struct STARHERMIT_API FStarhermitGameSessionNotice
{
	/** The session. (wire: `sessionId`) */
	FString SessionId;
	/** Why, e.g. "players_left" or "retention_expired". (wire: `reason`) */
	FString Reason;
};

DECLARE_MULTICAST_DELEGATE_OneParam(FOnStarhermitGameFrame, const FStarhermitJsonValue& /* Data */);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnStarhermitGameAchievement, const FStarhermitGameAchievementUnlock&);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnStarhermitGamePresence, const FString& /* UserId */, bool /* bOnline */);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnStarhermitGameServerError, const FString& /* Error */);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnStarhermitGameFrameTooLarge, int64 /* FrameBytes */, int64 /* LimitBytes */);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnStarhermitGameMembership, const FStarhermitGameMembershipChange&);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnStarhermitGameResumed, const FString& /* SessionId */, int64 /* LostMilliseconds */);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnStarhermitGameSessionNotice, const FStarhermitGameSessionNotice&);
DECLARE_MULTICAST_DELEGATE(FOnStarhermitGameReconnected);
/** Type, then the whole frame exactly as received. */
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnStarhermitGameUnknownFrame, const FString& /* Type */, const FStarhermitJsonValue& /* Frame */);

/**
 * The authoritative game-session socket, ws/v1/games?sessionId=...[&build=...][&maxMessage=...].
 *
 * Commands go up as {"type":"cmd","data":{...}}; nothing is relayed to other players directly - the
 * game's script or container decides what each participant receives, delivered as {"type":"game",
 * "data":...}. The SDK carries both without interpreting them: it never predicts, ticks or
 * fabricates authoritative state.
 *
 * Credential: the account session, or a launch token for the session's own game (a launch token
 * may only attach to sessions of the game it was issued for).
 *
 * Handshake refusals happen before the upgrade: 403 (not a participant), 409 build_mismatch (the
 * build query names a different build than GET /games/{slug} reports), 410 session_not_active.
 * A newer connection for the same player supersedes this one with close 1008, which stops
 * reconnection. After "abandoned" the session is over, so reconnection is switched off; after
 * "paused" the socket is closed and the reconnect is what resumes the world.
 *
 * The server never sends a frame larger than this connection's limit - maxMessage, capped by the
 * deployment - and says so with a frame_too_large error in its place (OnFrameTooLarge).
 *
 * A command is never resent after an ambiguous drop: the server may already have applied it.
 */
class STARHERMIT_API FStarhermitGameConnection : public FStarhermitConnection
{
public:
	/**
	 * @param InRest The client whose credentials authenticate the socket.
	 * @param InFactory Opens the socket.
	 * @param InSessionId The game session to attach to.
	 * @param bInUseLaunchToken Connect with the launch token for InGameSlug instead of the account.
	 * @param InGameSlug The game whose launch token to use; empty uses the options' GameSlug.
	 * @param InBuild Optional build id (GET /games/{slug} buildId) the client was made against; sent as ?build=.
	 * @param InMaxMessageBytes Largest frame this client can read, sent as ?maxMessage= (the server clamps it to 16 KB - 16 MB); 0 takes the deployment's ceiling.
	 */
	FStarhermitGameConnection(TSharedRef<FStarhermitRestClient> InRest, TSharedRef<IStarhermitWebSocketFactory> InFactory,
		const FString& InSessionId, bool bInUseLaunchToken = false, const FString& InGameSlug = FString(), const FString& InBuild = FString(), int32 InMaxMessageBytes = 0);

	/** The session this connection attaches to. */
	const FString& GetSessionId() const { return SessionId; }

	/** Sends {"type":"cmd","data":Data}. Data is game-defined; the server requires it to be present. */
	bool SendCommand(const FStarhermitJsonValue& Data, FStarhermitError* OutError = nullptr);

	/**
	 * Sends a realtime input sample: {"type":"cmd","data":{"type":"input","realtime":true,...Input}}.
	 * The server keeps only the latest per player per tick (rate-limited), so use it for sampled
	 * state such as movement, never for actions that must not be lost. Input must be a JSON object;
	 * its own "type" and "realtime" members are replaced.
	 */
	bool SendRealtimeInput(const FStarhermitJsonValue& Input, FStarhermitError* OutError = nullptr);

	/** "game": an authoritative payload from the game, untouched. */
	FOnStarhermitGameFrame OnGameFrame;
	/** "achievement": the game granted the local player an achievement. */
	FOnStarhermitGameAchievement OnAchievementUnlocked;
	/** "presence": another participant's socket connected or disconnected. */
	FOnStarhermitGamePresence OnPresenceChanged;
	/** "error": the server refused a command or a frame ({"type":"error","error":"..."}). */
	FOnStarhermitGameServerError OnServerError;
	/** "error" with code "frame_too_large": a frame was dropped because it exceeded this connection's limit. OnServerError is raised too. */
	FOnStarhermitGameFrameTooLarge OnFrameTooLarge;
	/** "membership": a player joined or left the running session. */
	FOnStarhermitGameMembership OnMembershipChanged;
	/** "resumed": the game server was restored or handed off; discard local prediction (LostMilliseconds bounds the rewind). */
	FOnStarhermitGameResumed OnSessionResumed;
	/** "paused": a persistent world was parked; the socket closes and reconnecting resumes it. */
	FOnStarhermitGameSessionNotice OnSessionPaused;
	/** "abandoned": the session ended without a result. Reconnection is switched off. */
	FOnStarhermitGameSessionNotice OnSessionAbandoned;
	/** Raised after a reconnect handshake: anything sent while the socket was down is gone; re-sync from the game's frames. */
	FOnStarhermitGameReconnected OnReconnected;
	/** Any frame type this SDK version does not know, preserved whole. */
	FOnStarhermitGameUnknownFrame OnUnknownFrame;

protected:
	virtual FString GetPath() const override;
	virtual EStarhermitCredential GetCredential() const override;
	virtual FString GetGameSlug() const override;
	virtual void BuildQuery(TArray<TPair<FString, FString>>& Query) const override;
	virtual void HandleText(const FString& Text) override;
	virtual void OnOpened(bool bReconnect) override;

private:
	FString SessionId;
	FString GameSlug;
	FString Build;
	int32 MaxMessageBytes = 0;
	bool bUseLaunchToken = false;
};
