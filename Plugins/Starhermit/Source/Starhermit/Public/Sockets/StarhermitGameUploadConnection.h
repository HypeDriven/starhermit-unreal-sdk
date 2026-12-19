// Copyright (c) 2026 Starhermit. MIT License.
#pragma once

#include "CoreMinimal.h"
#include "Core/StarhermitJson.h"
#include "Generated/StarhermitModels.h"
#include "Sockets/StarhermitConnection.h"

/** How a push applies its archive to an existing game (the mode query parameter). */
enum class EStarhermitGameUploadApply : uint8
{
	/** The archive is the whole game; files it omits are removed. The server's default. */
	Replace,
	/** Add or overwrite, and delete what the archive's remove.txt lists. */
	Merge
};

/** What the upload targets: an existing game (GameId set) or a new one created from the archive. */
struct STARHERMIT_API FStarhermitGameUploadTarget
{
	/** The owned game to push to; empty creates a new game. */
	FString GameId;
	/** For a create: the game's name, unless starhermit.txt has name=. */
	FString DisplayName;
	/** For a create: the page to open, unless starhermit.txt has launch=. */
	FString LaunchPath;
	/** For a push: replace (default) or merge. */
	EStarhermitGameUploadApply Apply = EStarhermitGameUploadApply::Replace;
};

/** The server's "ready" notice: the allowance is settled and bytes may flow. */
struct STARHERMIT_API FStarhermitGameUploadReady
{
	/** "create" (a new game) or "bundle" (a push to an existing one). (wire: `mode`) */
	FString Mode;
	/** "replace" or "merge". (wire: `apply`) */
	FString Apply;
	/** The largest archive this upload may send, in bytes. (wire: `limitBytes`) */
	int64 LimitBytes = 0;
	/** How often "progress" heartbeats arrive while the upload lands. (wire: `heartbeatSeconds`) */
	int32 HeartbeatSeconds = 0;
};

/** A "progress" heartbeat while the server publishes. */
struct STARHERMIT_API FStarhermitGameUploadProgress
{
	/** E.g. "publishing". (wire: `phase`) */
	FString Phase;
	/** Archive bytes the server received. (wire: `bytesReceived`) */
	int64 BytesReceived = 0;
};

/** The "result" frame: the HTTP route's success body plus its status. */
struct STARHERMIT_API FStarhermitGameUploadResult
{
	/** 200 for a push, 202 for one held until its WebAssembly is compiled (Bundle.bStaged), 201 for a create. (wire: `status`) */
	int32 Status = 0;
	/** True when the upload created a game (Created is filled); false for a push (Bundle is filled). */
	bool bCreated = false;
	/** For a push: what the bundle changed. */
	FStarhermitBrowserGameBundleResult Bundle;
	/** For a create: the new game. */
	FStarhermitBrowserGameFolderUpload Created;
	/** The whole frame as received. */
	FStarhermitJsonValue Frame;
};

/** Where an upload is. */
enum class EStarhermitGameUploadPhase : uint8
{
	Idle,
	/** Connecting, or connected and waiting for "ready". */
	WaitingForReady,
	/** Sending archive bytes. */
	Streaming,
	/** Every byte is sent; waiting for the caller to send complete (bAutoComplete off). */
	AwaitingComplete,
	/** "complete" was sent; waiting for "result" or "error". */
	Publishing,
	Succeeded,
	Failed,
	Aborted
};

DECLARE_MULTICAST_DELEGATE_OneParam(FOnStarhermitGameUploadReady, const FStarhermitGameUploadReady&);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnStarhermitGameUploadAcknowledged, int64 /* BytesReceived */);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnStarhermitGameUploadSent, int64 /* BytesSent */, int64 /* TotalBytes */);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnStarhermitGameUploadProgress, const FStarhermitGameUploadProgress&);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnStarhermitGameUploadResult, const FStarhermitGameUploadResult&);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnStarhermitGameUploadFailed, const FStarhermitError&);
/** Type, then the whole frame exactly as received. */
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnStarhermitGameUploadUnknownFrame, const FString& /* Type */, const FStarhermitJsonValue& /* Frame */);

/**
 * Streams a game's .tar.gz over ws/v1/game-upload - the transport for archives larger than the CDN
 * lets an HTTP body be. Same archive, allowance and answers as POST me/github-games/{id}/bundle and
 * POST me/github-games/upload. Account credential only (launch tokens are fenced out).
 *
 * Protocol: server "ready" {mode, apply, limitBytes, heartbeatSeconds} -> client binary chunks
 * (concatenated server-side, any size) -> server "ack" {bytesReceived} about every 8 MB -> client
 * {"type":"complete"} -> server "progress" heartbeats -> "result" {status, ...HTTP body} or "error"
 * {status, error, limitBytes?}. Nothing is published unless complete is sent: a socket that just
 * closes, or Abort() ({"type":"abort"}), publishes nothing.
 *
 * Upload() runs the whole flow. It refuses locally, before sending a byte, an archive larger than
 * the ready notice's limitBytes. Chunks are paced by the server's acks so at most
 * MaxUnacknowledgedBytes are in flight (keep it above the server's 8 MB ack interval).
 *
 * Never reconnects: a reattached socket would start a fresh upload, so a drop fails the upload
 * (before complete, nothing was published; after it, the outcome is unknown - check the game).
 */
class STARHERMIT_API FStarhermitGameUploadConnection : public FStarhermitConnection
{
public:
	/** Reads Count bytes at Offset into Out; false aborts the upload. */
	using FArchiveReader = TFunction<bool(int64 /* Offset */, int32 /* Count */, TArray<uint8>& /* Out */)>;

	/**
	 * @param InRest The client whose account session authenticates the socket.
	 * @param InFactory Opens the socket.
	 * @param InTarget The game to push to, or the details of the game to create.
	 */
	FStarhermitGameUploadConnection(TSharedRef<FStarhermitRestClient> InRest, TSharedRef<IStarhermitWebSocketFactory> InFactory,
		const FStarhermitGameUploadTarget& InTarget);
	virtual ~FStarhermitGameUploadConnection();

	/** Bytes per binary frame. Clamped to the options' MaxOutgoingMessageBytes. */
	int32 ChunkBytes = 256 * 1024;
	/** Most bytes sent beyond the last ack before sending pauses. Must exceed the server's ack interval (8 MB). */
	int64 MaxUnacknowledgedBytes = 32LL * 1024 * 1024;
	/** Send {"type":"complete"} as soon as the last byte is sent. Off: call SendComplete() yourself. */
	bool bAutoComplete = true;

	/** Connects (if needed) and uploads Archive: wait for ready, check the allowance, stream, complete. */
	bool Upload(TArray<uint8> Archive, FStarhermitError* OutError = nullptr);

	/** As Upload, pulling TotalBytes from Reader in chunks so the archive need not be in memory. */
	bool UploadFrom(int64 TotalBytes, FArchiveReader Reader, FStarhermitError* OutError = nullptr);

	/** Sends one chunk of archive bytes. Only after "ready" and before complete (manual streaming). */
	bool SendChunk(const TArray<uint8>& Bytes, FStarhermitError* OutError = nullptr);

	/** Sends {"type":"complete"}: the archive has been sent in full and may be published. */
	bool SendComplete(FStarhermitError* OutError = nullptr);

	/**
	 * Sends {"type":"abort"} and closes; the server discards what it received. False (and nothing is
	 * sent) once complete was sent, since publishing can no longer be taken back.
	 */
	bool Abort(FStarhermitError* OutError = nullptr);

	EStarhermitGameUploadPhase GetPhase() const { return Phase; }
	/** The ready notice, once received. */
	const TOptional<FStarhermitGameUploadReady>& GetReady() const { return Ready; }
	int64 GetBytesSent() const { return BytesSent; }
	int64 GetBytesAcknowledged() const { return BytesAcknowledged; }

	/** "ready": the allowance is settled. */
	FOnStarhermitGameUploadReady OnReady;
	/** "ack": the server has received this many bytes. */
	FOnStarhermitGameUploadAcknowledged OnAcknowledged;
	/** Raised after each chunk Upload sends. */
	FOnStarhermitGameUploadSent OnBytesSent;
	/** "progress": a publishing heartbeat. */
	FOnStarhermitGameUploadProgress OnProgress;
	/** "result": the upload was published. */
	FOnStarhermitGameUploadResult OnCompleted;
	/** "error" from the server, a local refusal (archive over the allowance), or a dropped socket. */
	FOnStarhermitGameUploadFailed OnFailed;
	/** Any frame type this SDK version does not know, preserved whole. */
	FOnStarhermitGameUploadUnknownFrame OnUnknownFrame;

protected:
	virtual FString GetPath() const override;
	virtual void BuildQuery(TArray<TPair<FString, FString>>& Query) const override;
	virtual void HandleText(const FString& Text) override;
	virtual void OnOpened(bool bReconnect) override;

private:
	bool Begin(int64 TotalBytes, FArchiveReader Reader, FStarhermitError* OutError);
	void HandleReady(const FStarhermitJsonValue& Frame);
	void Pump();
	void Fail(const FStarhermitError& Error);
	void HandleStateChanged(EStarhermitConnectionState NewState);
	bool IsActive() const;
	static FStarhermitError MakeError(const FString& Message);

	FStarhermitGameUploadTarget Target;
	EStarhermitGameUploadPhase Phase = EStarhermitGameUploadPhase::Idle;
	TOptional<FStarhermitGameUploadReady> Ready;
	FArchiveReader Reader;
	int64 TotalBytes = -1;
	int64 BytesSent = 0;
	int64 BytesAcknowledged = 0;
	bool bPumping = false;
	FDelegateHandle StateHandle;
};
