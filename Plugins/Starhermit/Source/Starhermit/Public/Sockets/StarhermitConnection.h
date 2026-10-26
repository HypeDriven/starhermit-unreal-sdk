// Copyright (c) 2026 Starhermit. MIT License.
#pragma once

#include "CoreMinimal.h"
#include "Core/StarhermitPlatform.h"
#include "Core/StarhermitRestClient.h"
#include "Core/StarhermitTypes.h"

DECLARE_MULTICAST_DELEGATE_OneParam(FOnStarhermitConnectionStateChanged, EStarhermitConnectionState);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnStarhermitConnectionClosed, int32 /* Code */, const FString& /* Reason */);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnStarhermitConnectionError, const FStarhermitError&);

/** Close codes the SDK treats as decisions rather than hiccups. */
struct STARHERMIT_API FStarhermitCloseCodes
{
	static constexpr int32 Normal = 1000;
	static constexpr int32 GoingAway = 1001;
	static constexpr int32 Abnormal = 1006;
	static constexpr int32 PolicyViolation = 1008;
	static constexpr int32 MessageTooBig = 1009;
	static constexpr int32 InternalError = 1011;
	static constexpr int32 Unauthorized = 4001;
	static constexpr int32 Forbidden = 4003;
};

/** A connection's counters, for diagnostics. */
struct STARHERMIT_API FStarhermitConnectionDiagnostics
{
	FString Name;
	EStarhermitConnectionState State = EStarhermitConnectionState::Disconnected;
	int32 QueueDepth = 0;
	int32 ReconnectAttempts = 0;
	double LastActivitySeconds = 0;
};

/**
 * The state machine every Starhermit socket shares: credentials, connecting, ordered sends, a
 * bounded queue while (re)connecting, reconnection and event dispatch. Each protocol subclass only
 * describes its path, query and frames.
 *
 * Every handshake - including each reconnect - fetches a fresh connection ticket first (a ticket is
 * spent by the handshake that presents it) and sends it as ?ticket= with no Authorization header.
 * Only a 404 from the ticket endpoint (a deployment that predates tickets) falls back to the token.
 * A launch-scoped socket buys its ticket with the launch token, never the account session, because
 * the ticket copies the claims of whatever bought it. A dedicated-server token never asks for one.
 *
 * Reconnection stops on authorization and policy closes, and OnOpened(true) lets the protocol
 * refetch or rejoin, because membership may not have survived the drop.
 *
 * Single-threaded: call from the game thread; every event is raised there.
 */
class STARHERMIT_API FStarhermitConnection : public TSharedFromThis<FStarhermitConnection>
{
public:
	using FConnectCallback = TFunction<void(const TStarhermitResult<FStarhermitNoContent>&)>;

	FStarhermitConnection(TSharedRef<FStarhermitRestClient> InRest, TSharedRef<IStarhermitWebSocketFactory> InFactory, const FString& InName);
	virtual ~FStarhermitConnection();

	/** Opens the socket. OnDone reports the first handshake's outcome. Connecting twice is a no-op. */
	void Connect(FConnectCallback OnDone = nullptr);

	/** Closes gracefully and stops reconnecting. Queued messages are dropped. */
	void Close();

	/**
	 * Sends a text frame. While (re)connecting it is queued, in order, up to the configured cap.
	 * Returns false (and fills OutError) when disconnected, the queue is full or the frame is too big.
	 */
	bool SendText(const FString& Text, FStarhermitError* OutError = nullptr);
	bool SendBinary(const TArray<uint8>& Bytes, FStarhermitError* OutError = nullptr);

	EStarhermitConnectionState GetState() const { return State; }
	bool IsConnected() const { return State == EStarhermitConnectionState::Connected; }
	const FString& GetName() const { return Name; }
	FStarhermitConnectionDiagnostics GetDiagnostics() const;

	/** Reconnect after an unexpected drop. On by default. */
	bool bAutoReconnect = true;

	FOnStarhermitConnectionStateChanged OnStateChanged;
	/** The server (or network) closed the socket. Raised before any reconnect starts. */
	FOnStarhermitConnectionClosed OnClosed;
	/** A failure the caller should know about: a refused handshake, an unreadable frame, giving up. */
	FOnStarhermitConnectionError OnError;

protected:
	/** Route below /ws/v1/, e.g. "chat". */
	virtual FString GetPath() const = 0;
	virtual EStarhermitCredential GetCredential() const { return EStarhermitCredential::Account; }
	/** The game whose launch token a Launch-credential socket uses. */
	virtual FString GetGameSlug() const { return FString(); }
	virtual void BuildQuery(TArray<TPair<FString, FString>>& Query) const {}
	virtual void HandleText(const FString& Text) = 0;
	virtual void HandleBinary(const TArray<uint8>& Bytes) {}
	/** After every successful handshake. bReconnect is true after a drop: rejoin or refetch here. */
	virtual void OnOpened(bool bReconnect) {}
	/** Whether a close with this code is worth reconnecting after. */
	virtual bool ShouldReconnectAfterClose(int32 Code) const;
	/** Delay before reconnect attempt number Attempt (1-based); false gives up. */
	virtual bool GetReconnectDelay(int32 Attempt, double& OutSeconds);
	/** Called when a reconnect handshake is refused with 401/403 (the seat or session is gone). */
	virtual void OnReconnectRefused(const FStarhermitError& Error) {}

	FStarhermitRestClient& GetRest() const { return *Rest; }
	void Log(EStarhermitLogLevel Level, const FString& Message) const;
	void ReportError(const FStarhermitError& Error);
	/** Seconds since anything was received, for keepalive logic. */
	double SecondsSinceLastReceive() const;
	/** Drops the current socket without a close handshake and reconnects (a dead connection). */
	void ForceReconnect(const FString& Why);

private:
	struct FPending
	{
		bool bText = true;
		FString Text;
		TArray<uint8> Bytes;
	};

	struct FCredential
	{
		FString Ticket;
		FString Token;
	};

	void SetState(EStarhermitConnectionState NewState);
	void Open(bool bReconnect);
	void ResolveCredential(TFunction<void(const TStarhermitResult<FCredential>&)> OnResolved);
	void IssueTicket(EStarhermitCredential Credential, const FString& Slug, const FString& FallbackToken, TFunction<void(const TStarhermitResult<FCredential>&)> OnResolved);
	void OpenSocket(const FCredential& Credential, bool bReconnect);
	FString BuildUrl(const FString& CredentialName, const FString& CredentialValue) const;
	void HandleConnected(uint64 Generation, bool bReconnect);
	void HandleConnectionError(uint64 Generation, const FString& Error);
	void HandleClosed(uint64 Generation, int32 Code, const FString& Reason, bool bClean);
	void HandleFailure(const FStarhermitError& Error, bool bReconnect);
	void ScheduleReconnect();
	void DetachSocket(bool bClose);
	void CompleteConnect(const TStarhermitResult<FStarhermitNoContent>& Result);
	void Flush();
	bool Enqueue(FPending&& Item, int32 Size, FStarhermitError* OutError);

	TSharedRef<FStarhermitRestClient> Rest;
	TSharedRef<IStarhermitWebSocketFactory> Factory;
	FString Name;
	EStarhermitConnectionState State = EStarhermitConnectionState::Disconnected;
	TSharedPtr<IStarhermitWebSocket> Socket;
	uint64 SocketGeneration = 0;
	TArray<FPending> Queue;
	FConnectCallback PendingConnect;
	uint64 ConnectTimer = 0;
	uint64 ReconnectTimer = 0;
	int32 ReconnectAttempts = 0;
	double LastReceive = 0;
	FStarhermitRequestHandle TicketRequest;
};
