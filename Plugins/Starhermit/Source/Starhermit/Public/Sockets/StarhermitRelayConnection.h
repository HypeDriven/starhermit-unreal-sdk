// Copyright (c) 2026 Starhermit. MIT License.
#pragma once

#include "CoreMinimal.h"
#include "Core/StarhermitJson.h"
#include "Sockets/StarhermitConnection.h"

DECLARE_MULTICAST_DELEGATE_OneParam(FOnStarhermitRelayPayload, const TArray<uint8>& /* Payload */);
DECLARE_MULTICAST_DELEGATE(FOnStarhermitRelayRejoined);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnStarhermitRelayRejoinFailed, const FStarhermitError&);
/** Type (empty when the text was not a typed JSON object), then the frame (Missing when not JSON). */
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnStarhermitRelayUnknownFrame, const FString& /* Type */, const FStarhermitJsonValue& /* Frame */);

/**
 * The peer relay socket, ws/v1/relay?sessionId=...&titleId=... - opaque bytes fanned out to every
 * other peer in the relay session, with no sender prefix (put the sender in your own payload if the
 * game needs it). The server never sends text and never answers: an over-budget frame is dropped
 * silently, and only a sender that stays over budget is closed (1008). Frames over the server's
 * size cap (default 4 KB) close with 1009.
 *
 * Membership: the socket is refused (403) unless the caller is on the relay's roster, and the server
 * takes the caller OFF the roster whenever the socket ends. So the caller must POST
 * relay/{id}/join before the first connect (JoinAndConnect does both), and every reconnect has to
 * rejoin first: this class starts that rejoin when each reconnect attempt is scheduled, before the
 * handshake. A rejoin refused for good (403/404/503) stops reconnecting and raises
 * OnRejoinFailed; a 409 (already joined, or full) or a transient failure lets the attempt proceed.
 *
 * Credential: the account session, or a launch token whose game owns the relay's bound match.
 */
class STARHERMIT_API FStarhermitRelayConnection : public FStarhermitConnection
{
public:
	/**
	 * @param InRest The client whose credentials authenticate the socket and the rejoin.
	 * @param InFactory Opens the socket.
	 * @param InSessionId The relay session (from POST relay).
	 * @param InTitleId The catalog title (or, for a launch token, the game's uid) the relay belongs to.
	 * @param bInUseLaunchToken Connect and rejoin with the launch token for InGameSlug instead of the account.
	 * @param InGameSlug The game whose launch token to use; empty uses the options' GameSlug.
	 */
	FStarhermitRelayConnection(TSharedRef<FStarhermitRestClient> InRest, TSharedRef<IStarhermitWebSocketFactory> InFactory,
		const FString& InSessionId, const FString& InTitleId, bool bInUseLaunchToken = false, const FString& InGameSlug = FString());
	virtual ~FStarhermitRelayConnection();

	/** The relay session this connection attaches to. */
	const FString& GetSessionId() const { return SessionId; }

	/** Joins the relay roster over REST (relay.joinSession), then connects. A 409 (already joined) still connects. */
	void JoinAndConnect(FConnectCallback OnDone = nullptr);

	/** Sends a frame to every other peer, bytes untouched. */
	bool SendPayload(const TArray<uint8>& Payload, FStarhermitError* OutError = nullptr);

	/** A frame from another peer, bytes exactly as sent. */
	FOnStarhermitRelayPayload OnPayloadReceived;
	/** Raised after a reconnect handshake succeeded (the roster was rejoined first). */
	FOnStarhermitRelayRejoined OnRejoined;
	/** The roster refused the rejoin for good; reconnection has stopped. */
	FOnStarhermitRelayRejoinFailed OnRejoinFailed;
	/** A text frame, which this protocol does not define, preserved in case a deployment starts sending them. */
	FOnStarhermitRelayUnknownFrame OnUnknownFrame;

protected:
	virtual FString GetPath() const override;
	virtual EStarhermitCredential GetCredential() const override;
	virtual FString GetGameSlug() const override;
	virtual void BuildQuery(TArray<TPair<FString, FString>>& Query) const override;
	virtual void HandleText(const FString& Text) override;
	virtual void HandleBinary(const TArray<uint8>& Bytes) override;
	virtual void OnOpened(bool bReconnect) override;
	virtual bool GetReconnectDelay(int32 Attempt, double& OutSeconds) override;

private:
	void Rejoin(TFunction<void(const FStarhermitError* /* Error, null on success */)> OnDone);

	TSharedRef<FStarhermitRestClient> RestRef;
	FString SessionId;
	FString TitleId;
	FString GameSlug;
	bool bUseLaunchToken = false;
	FStarhermitRequestHandle JoinRequest;
};
