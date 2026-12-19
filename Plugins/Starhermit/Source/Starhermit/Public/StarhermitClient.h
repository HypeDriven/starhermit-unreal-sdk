// Copyright (c) 2026 Starhermit. MIT License.
#pragma once

#include "CoreMinimal.h"
#include "Core/StarhermitOptions.h"
#include "Core/StarhermitRestClient.h"
#include "Core/StarhermitSession.h"
#include "Generated/StarhermitApiSet.h"
#include "Sockets/StarhermitConnection.h"

class FStarhermitChatConnection;
class FStarhermitVoiceConnection;
class FStarhermitGameConnection;
class FStarhermitRealtimeConnection;
class FStarhermitRelayConnection;
class FStarhermitGameUploadConnection;
struct FStarhermitGameUploadTarget;
enum class EStarhermitVoiceProtocol : uint8;

/** The server clock as last measured. Advisory: nothing the server decides is re-decided from it. */
struct STARHERMIT_API FStarhermitServerClock
{
	bool bSynchronized = false;
	/** Server minus local clock, in seconds. */
	double OffsetSeconds = 0;
	double RoundTripSeconds = 0;
	/** Local monotonic time of the measurement. */
	double MeasuredAt = 0;
};

/** A snapshot for diagnostics: no secrets. */
struct STARHERMIT_API FStarhermitClientDiagnostics
{
	bool bSignedIn = false;
	FString UserId;
	TOptional<FDateTime> TokenExpiresAt;
	FStarhermitRestDiagnostics Rest;
	TArray<FStarhermitConnectionDiagnostics> Connections;
	FStarhermitServerClock Clock;
};

/**
 * The entry point: one client per environment. Every typed service is an accessor inherited from
 * FStarhermitApiSet (Auth(), Me(), Leaderboards(), Game(TEXT("chess")), ...), and the Create*Connection
 * factories open the WebSocket protocols. Creating a client performs no I/O; Initialize() loads any
 * stored session.
 *
 * Inside the engine, UStarhermitSubsystem creates and owns one with the engine adapters filled in.
 * Outside it (tests, tools), supply Transport and Scheduler in the options yourself.
 *
 * Call everything from the game thread. Shutdown() cancels requests and closes sockets; two clients
 * can run side by side against different environments.
 */
class STARHERMIT_API FStarhermitClient : public FStarhermitApiSet, public TSharedFromThis<FStarhermitClient>
{
public:
	/** Validates the options and builds a client; null (with OutError) when they are unusable. */
	static TSharedPtr<FStarhermitClient> Create(const FStarhermitOptions& Options, FString* OutError = nullptr);

	virtual ~FStarhermitClient() override;

	/** Loads a stored session from the token store. Returns whether one was found. */
	bool Initialize();

	const FStarhermitOptions& GetOptions() const { return Rest->GetOptions(); }
	FStarhermitRestClient& GetRest() const { return *Rest; }
	FStarhermitSessionManager& GetSessions() const { return *Sessions; }
	FStarhermitScopedCredentials& GetCredentials() const { return *Credentials; }
	bool IsSignedIn() const { return Sessions->IsSignedIn(); }

	/**
	 * Sends any request through the pipeline (credentials, refresh, retries, typed errors). For routes
	 * a deployment adds before this SDK types them, and for the routes the coverage manifest classifies.
	 */
	FStarhermitRequestHandle SendRaw(FStarhermitRequest Request, FStarhermitApiCallback OnComplete) const;

	/** Reads the server clock and records the offset, crediting half the round trip to the reading. */
	void SynchronizeClock(TFunction<void(const TStarhermitResult<FStarhermitServerClock>&)> OnComplete = nullptr);
	const FStarhermitServerClock& GetServerClock() const { return Clock; }
	/** The server's time now, by the last synchronization (local UTC when never synchronized). */
	FDateTime GetServerNow() const;

	TSharedRef<FStarhermitChatConnection> CreateChatConnection();
	TSharedRef<FStarhermitVoiceConnection> CreateVoiceConnection(const FString& RoomId, EStarhermitVoiceProtocol Protocol);
	TSharedRef<FStarhermitVoiceConnection> CreateVoiceConnection(const FString& RoomId);
	/** An authoritative game session's socket; bUseLaunchToken authorises with GameSlug's launch token. */
	TSharedRef<FStarhermitGameConnection> CreateGameConnection(const FString& SessionId, bool bUseLaunchToken = false, const FString& GameSlug = FString(), const FString& Build = FString(), int32 MaxMessageBytes = 0);
	/** A realtime room's socket; bAddressedFrames opens it with ?proto=2, so a host can address frames to chosen participants. */
	TSharedRef<FStarhermitRealtimeConnection> CreateRealtimeConnection(const FString& RoomId, bool bUseLaunchToken = false, const FString& GameSlug = FString(), bool bAddressedFrames = false);
	TSharedRef<FStarhermitRelayConnection> CreateRelayConnection(const FString& SessionId, const FString& TitleId, bool bUseLaunchToken = false, const FString& GameSlug = FString());
	TSharedRef<FStarhermitGameUploadConnection> CreateGameUploadConnection(const FStarhermitGameUploadTarget& Target);

	/** Cancels every request in flight and closes every connection this client created. */
	void Shutdown();

	FStarhermitClientDiagnostics GetDiagnostics() const;

	/** The socket factory; asserts when the options supplied none. */
	TSharedRef<IStarhermitWebSocketFactory> GetSocketFactory() const;

	/** Tracks a connection so Shutdown() and diagnostics reach it. */
	void TrackConnection(const TSharedRef<FStarhermitConnection>& Connection);

private:
	FStarhermitClient(TSharedRef<FStarhermitRestClient> InRest, TSharedRef<FStarhermitSessionManager> InSessions, TSharedRef<FStarhermitScopedCredentials> InCredentials);

	TSharedRef<FStarhermitRestClient> Rest;
	TSharedRef<FStarhermitSessionManager> Sessions;
	TSharedRef<FStarhermitScopedCredentials> Credentials;
	TArray<TWeakPtr<FStarhermitConnection>> Connections;
	FStarhermitServerClock Clock;
};
