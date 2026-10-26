// Copyright (c) 2026 Starhermit. MIT License.
#pragma once

#include "CoreMinimal.h"

/**
 * The seams between the SDK and the machine it runs on. The engine module supplies
 * implementations over FHttpModule, the WebSockets module and FTSTicker; tests supply fakes. Every
 * protocol decision lives above these interfaces, so it is the same code - and the same tests -
 * whatever sits underneath.
 *
 * Threading: every callback an implementation delivers must arrive on the game thread (or, for a
 * server without one, on the single thread that drives the client). The SDK takes no locks.
 */

enum class EStarhermitLogLevel : uint8
{
	Verbose,
	Info,
	Warning,
	Error,
	None
};

/** One HTTP request, fully built. */
struct STARHERMIT_API FStarhermitHttpRequest
{
	FString Method;
	FString Url;
	TArray<TPair<FString, FString>> Headers;
	TArray<uint8> Body;
	double TimeoutSeconds = 30.0;
};

/** One HTTP response, or the reason there was none. */
struct STARHERMIT_API FStarhermitHttpResponse
{
	/** HTTP status; 0 when the transport failed before any answer. */
	int32 Status = 0;
	bool bTimedOut = false;
	/** Transport failure detail, for logs. Never contains a credential. */
	FString TransportError;
	TArray<TPair<FString, FString>> Headers;
	TArray<uint8> Body;

	bool HasStatus() const { return Status > 0; }
	FString GetHeader(const FString& Name) const;
};

/** An HTTP exchange in flight. */
class STARHERMIT_API IStarhermitHttpCall
{
public:
	virtual ~IStarhermitHttpCall() = default;
	/** Abandons the exchange. The completion callback must not run afterwards. */
	virtual void Cancel() = 0;
};

class STARHERMIT_API IStarhermitHttpTransport
{
public:
	virtual ~IStarhermitHttpTransport() = default;

	/**
	 * Sends one request. OnComplete runs exactly once unless the call is cancelled, and may run
	 * before Send returns.
	 */
	virtual TSharedPtr<IStarhermitHttpCall> Send(const FStarhermitHttpRequest& Request, TFunction<void(const FStarhermitHttpResponse&)> OnComplete) = 0;
};

/** Clock and timers. */
class STARHERMIT_API IStarhermitScheduler
{
public:
	virtual ~IStarhermitScheduler() = default;

	/** Monotonic seconds, for durations and budgets. */
	virtual double NowSeconds() const = 0;

	/** Wall-clock UTC, for token expiry and Retry-After dates. */
	virtual FDateTime UtcNow() const = 0;

	/** Runs Callback once after DelaySeconds. Returns a handle for CancelTimer; never 0. */
	virtual uint64 Schedule(double DelaySeconds, TFunction<void()> Callback) = 0;

	/** Cancels a pending timer. Unknown or already-fired handles are ignored. */
	virtual void CancelTimer(uint64 Handle) = 0;
};

/** What the token store persists: the account session's token pair. */
struct STARHERMIT_API FStarhermitStoredSession
{
	FString AccessToken;
	FString RefreshToken;
	FString UserId;
};

/**
 * Persists the account session between runs. The plugin ships an in-memory store only: a store
 * that claims to be secure has to come from the platform (a keychain, a console's save system).
 */
class STARHERMIT_API IStarhermitTokenStore
{
public:
	virtual ~IStarhermitTokenStore() = default;
	virtual bool Load(FStarhermitStoredSession& Out) = 0;
	virtual void Save(const FStarhermitStoredSession& Session) = 0;
	virtual void Clear() = 0;
};

class STARHERMIT_API IStarhermitLogger
{
public:
	virtual ~IStarhermitLogger() = default;
	/** Messages arrive already redacted. */
	virtual void Log(EStarhermitLogLevel Level, const FString& Message) = 0;
};

/** One operation's outcome, for an injected telemetry sink. Never URLs, bodies or player content. */
struct STARHERMIT_API FStarhermitTelemetryEvent
{
	FString Name;
	FString OperationId;
	double DurationSeconds = 0;
	int32 StatusFamily = 0;
	int32 Retries = 0;
	FString RequestId;
	FString Outcome;
};

class STARHERMIT_API IStarhermitTelemetrySink
{
public:
	virtual ~IStarhermitTelemetrySink() = default;
	virtual void Record(const FStarhermitTelemetryEvent& Event) = 0;
};

/** Callbacks a WebSocket delivers. Any may be unset. */
struct STARHERMIT_API FStarhermitWebSocketEvents
{
	TFunction<void()> OnConnected;
	/** The handshake or connection failed before a close frame. */
	TFunction<void(const FString& Error)> OnConnectionError;
	/** The socket closed. bClean is true when a close frame was exchanged. */
	TFunction<void(int32 Code, const FString& Reason, bool bClean)> OnClosed;
	TFunction<void(const FString& Text)> OnText;
	TFunction<void(const TArray<uint8>& Bytes)> OnBinary;
};

class STARHERMIT_API IStarhermitWebSocket
{
public:
	virtual ~IStarhermitWebSocket() = default;
	virtual void Connect() = 0;
	virtual void SendText(const FString& Text) = 0;
	virtual void SendBinary(const TArray<uint8>& Bytes) = 0;
	virtual void Close(int32 Code, const FString& Reason) = 0;
	virtual bool IsConnected() const = 0;
};

class STARHERMIT_API IStarhermitWebSocketFactory
{
public:
	virtual ~IStarhermitWebSocketFactory() = default;

	/** Creates an unconnected socket. Headers go on the handshake where the platform allows it. */
	virtual TSharedRef<IStarhermitWebSocket> Create(
		const FString& Url,
		const TArray<TPair<FString, FString>>& Headers,
		FStarhermitWebSocketEvents Events) = 0;
};

/** A connected UDP socket, for the optional voice UDP transport. */
class STARHERMIT_API IStarhermitUdpSocket
{
public:
	virtual ~IStarhermitUdpSocket() = default;
	virtual void Send(const TArray<uint8>& Datagram) = 0;
	virtual void Close() = 0;
};

class STARHERMIT_API IStarhermitUdpSocketFactory
{
public:
	virtual ~IStarhermitUdpSocketFactory() = default;

	/**
	 * Opens a socket that sends to Host:Port and delivers every datagram received from it to
	 * OnDatagram (on the game thread). Null when UDP is unavailable here.
	 */
	virtual TSharedPtr<IStarhermitUdpSocket> Open(const FString& Host, int32 Port, TFunction<void(const TArray<uint8>&)> OnDatagram) = 0;
};

/**
 * Signs public-key challenges. The SDK never generates or stores a private key: the platform's
 * keystore (or the game) owns it. KeyType is "Ed25519", "ECDSA-P256" or "RSA-PSS".
 */
class STARHERMIT_API IStarhermitSigner
{
public:
	virtual ~IStarhermitSigner() = default;
	virtual FString GetKeyType() const = 0;
	/** The public key as the API expects it in keyData. */
	virtual FString GetPublicKeyData() const = 0;
	/** Signs Payload; calls back with the signature bytes, or bOk=false. */
	virtual void Sign(const TArray<uint8>& Payload, TFunction<void(bool bOk, const TArray<uint8>& Signature)> OnSigned) = 0;
};

/** The default store: the session lives as long as the client. */
class STARHERMIT_API FStarhermitMemoryTokenStore : public IStarhermitTokenStore
{
public:
	virtual bool Load(FStarhermitStoredSession& Out) override;
	virtual void Save(const FStarhermitStoredSession& Session) override;
	virtual void Clear() override;

private:
	TOptional<FStarhermitStoredSession> Stored;
};
