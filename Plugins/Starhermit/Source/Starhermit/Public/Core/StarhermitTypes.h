// Copyright (c) 2026 Starhermit. MIT License.
#pragma once

#include "CoreMinimal.h"
#include "Core/StarhermitJson.h"

#include "StarhermitTypes.generated.h"

/** The SDK's version, sent on every request as X-Starhermit-SDK-Version. */
#define STARHERMIT_SDK_VERSION TEXT("0.1.0")

/** Why an operation did not produce a value. */
UENUM(BlueprintType)
enum class EStarhermitErrorKind : uint8
{
	None UMETA(DisplayName = "None"),
	/** The API answered with a non-success status. Status, ErrorCode and Message say why. */
	Api UMETA(DisplayName = "API refusal"),
	/** The request never got an HTTP answer: DNS, TLS, connection reset. */
	Transport UMETA(DisplayName = "Transport failure"),
	/** No answer within the request or connect timeout. */
	Timeout UMETA(DisplayName = "Timeout"),
	/** The caller cancelled the operation. */
	Cancelled UMETA(DisplayName = "Cancelled"),
	/** The answer arrived but was not the shape the contract promises. */
	Serialization UMETA(DisplayName = "Unreadable response"),
	/** A socket protocol rule was broken (queue full, frame too large, not connected). */
	Protocol UMETA(DisplayName = "Protocol error"),
	/** A capability this platform or configuration lacks (no signer, no launch token, ...). */
	FeatureUnavailable UMETA(DisplayName = "Feature unavailable")
};

/** Which credential a request carries. */
UENUM(BlueprintType)
enum class EStarhermitCredential : uint8
{
	/** Anonymous. */
	None,
	/** The signed-in account's access token; the request fails locally when nobody is signed in. */
	Account,
	/** The account's token when there is one, anonymous otherwise. */
	AccountOptional,
	/** A game-scoped launch token for the request's game slug. */
	Launch,
	/** A dedicated-server token. */
	Server
};

/** Where a socket connection is in its life. */
UENUM(BlueprintType)
enum class EStarhermitConnectionState : uint8
{
	Disconnected,
	Connecting,
	Connected,
	/** Dropped unexpectedly; waiting to try again. */
	Reconnecting,
	Closing,
	/** Gave up: refused, policy close, or retries exhausted. Connect() starts over. */
	Faulted
};

/**
 * Everything known about a failed operation. Secrets are already removed: headers, query
 * parameters and JSON members are redacted by name before anything is kept here.
 */
USTRUCT(BlueprintType)
struct STARHERMIT_API FStarhermitError
{
	GENERATED_BODY()

	/** What kind of failure this is. */
	UPROPERTY(BlueprintReadOnly, Category = "Starhermit|Error")
	EStarhermitErrorKind Kind = EStarhermitErrorKind::None;

	/** HTTP status for an API refusal; 0 otherwise. */
	UPROPERTY(BlueprintReadOnly, Category = "Starhermit|Error")
	int32 Status = 0;

	/** Human-readable message: the server's own words when it gave any. */
	UPROPERTY(BlueprintReadOnly, Category = "Starhermit|Error")
	FString Message;

	/** Machine-readable code such as "rate_limited" or "cloud_save_quota_exceeded", when the API sent one. */
	UPROPERTY(BlueprintReadOnly, Category = "Starhermit|Error")
	FString ErrorCode;

	/** The operation id ("games.getInfo") that failed. */
	UPROPERTY(BlueprintReadOnly, Category = "Starhermit|Error")
	FString OperationId;

	/** HTTP method of the failed request. */
	UPROPERTY(BlueprintReadOnly, Category = "Starhermit|Error")
	FString Method;

	/** Redacted URL of the failed request. */
	UPROPERTY(BlueprintReadOnly, Category = "Starhermit|Error")
	FString Path;

	/** The deployment's request or trace id, for support. */
	UPROPERTY(BlueprintReadOnly, Category = "Starhermit|Error")
	FString RequestId;

	/** Seconds the server asked the caller to wait (Retry-After), or a negative number when it did not. */
	UPROPERTY(BlueprintReadOnly, Category = "Starhermit|Error")
	double RetryAfterSeconds = -1.0;

	/** Which limit refused the request ("cloud_saves.max_bytes"), when the body names one. */
	UPROPERTY(BlueprintReadOnly, Category = "Starhermit|Error")
	FString LimitKey;

	/** For a 412: the version current on the server now. */
	UPROPERTY(BlueprintReadOnly, Category = "Starhermit|Error")
	FString CurrentETag;

	/** For FeatureUnavailable: a stable reason such as "adapter_not_configured". */
	UPROPERTY(BlueprintReadOnly, Category = "Starhermit|Error")
	FString FeatureReason;

	/** The response body, redacted and size-capped. */
	UPROPERTY(BlueprintReadOnly, Category = "Starhermit|Error")
	FString Body;

	/** The limit in force, from the body's "limit". */
	TOptional<int64> Limit;

	/** How much of the limit is used, from the body's "used". */
	TOptional<int64> Used;

	/** On a 402 purchase_required: what access to the game costs, in Plucks. */
	TOptional<int64> Price;

	/** Validation failures keyed by wire field name. */
	TMap<FString, TArray<FString>> ValidationErrors;

	bool IsApi(int32 InStatus) const { return Kind == EStarhermitErrorKind::Api && Status == InStatus; }
	bool IsNotFound() const { return IsApi(404); }
	bool IsUnauthorized() const { return IsApi(401); }
	bool IsForbidden() const { return IsApi(403); }
	bool IsConflict() const { return IsApi(409); }
	bool IsPreconditionFailed() const { return IsApi(412); }
	bool IsRateLimited() const { return IsApi(429); }
	/** 413 (one payload too large) or 507 (account storage full): a quota, never an outage. */
	bool IsQuotaExceeded() const { return IsApi(413) || IsApi(507); }
	bool IsCancelled() const { return Kind == EStarhermitErrorKind::Cancelled; }

	/** "Starhermit API returned 404: Game not found (GET games/x) [request abc]" and similar. */
	FString ToString() const;

	static FStarhermitError Make(EStarhermitErrorKind Kind, const FString& Message);
	static FStarhermitError Cancelled(const FString& OperationId);
	static FStarhermitError FeatureUnavailable(const FString& Feature, const FString& Reason, const FString& Message);
};

/** What a sign-in produced, without the tokens (those stay inside the session manager). */
USTRUCT(BlueprintType)
struct STARHERMIT_API FStarhermitSessionInfo
{
	GENERATED_BODY()

	/** The signed-in account's id. */
	UPROPERTY(BlueprintReadOnly, Category = "Starhermit")
	FString UserId;

	/** How the session began: "public_key", "oauth", ... */
	UPROPERTY(BlueprintReadOnly, Category = "Starhermit")
	FString AuthenticationMethod;

	/** When the access token expires (it is refreshed automatically). Zero ticks when unknown. */
	UPROPERTY(BlueprintReadOnly, Category = "Starhermit")
	FDateTime ExpiresAt;
};

/** Stable reasons a FeatureUnavailable error carries. */
struct STARHERMIT_API FStarhermitFeatureReasons
{
	static const TCHAR* AdapterNotConfigured;
	static const TCHAR* NotSignedIn;
	static const TCHAR* NotBuilt;
};

/** A success with no body (the API's 204, or an Ok() with nothing in it). */
USTRUCT(BlueprintType)
struct STARHERMIT_API FStarhermitNoContent
{
	GENERATED_BODY()
};

/** Bytes downloaded from the API, with what the response said about them. */
USTRUCT(BlueprintType)
struct STARHERMIT_API FStarhermitBinary
{
	GENERATED_BODY()

	/** The bytes, exactly as served. */
	UPROPERTY(BlueprintReadOnly, Category = "Starhermit")
	TArray<uint8> Data;

	/** The Content-Type header. */
	UPROPERTY(BlueprintReadOnly, Category = "Starhermit")
	FString ContentType;

	/** The file name from Content-Disposition, when there is one. */
	UPROPERTY(BlueprintReadOnly, Category = "Starhermit")
	FString FileName;

	/** The ETag header: the version of what was downloaded, when versioned. */
	UPROPERTY(BlueprintReadOnly, Category = "Starhermit")
	FString ETag;

	/** True when a conditional download answered 304: nothing changed and Data is empty. */
	UPROPERTY(BlueprintReadOnly, Category = "Starhermit")
	bool bNotModified = false;
};

/** Metadata of the response a result came from. */
struct STARHERMIT_API FStarhermitResponseInfo
{
	int32 Status = 0;
	FString RequestId;
	TArray<TPair<FString, FString>> Headers;

	/** A header by case-insensitive name; empty when absent. */
	FString GetHeader(const FString& Name) const;
};

/**
 * The outcome of one operation: a value, or an error - never both, never neither. Every operation
 * calls back exactly once, cancellation included.
 */
template <typename T>
class TStarhermitResult
{
public:
	static TStarhermitResult Success(T InValue, FStarhermitResponseInfo InInfo = FStarhermitResponseInfo())
	{
		TStarhermitResult Result;
		Result.Value = MoveTemp(InValue);
		Result.Info = MoveTemp(InInfo);
		return Result;
	}

	static TStarhermitResult Failure(FStarhermitError InError)
	{
		check(InError.Kind != EStarhermitErrorKind::None);
		TStarhermitResult Result;
		Result.Error = MoveTemp(InError);
		return Result;
	}

	bool IsOk() const { return Value.IsSet(); }
	bool IsError() const { return !Value.IsSet(); }

	/** The value. Only valid when IsOk(). */
	const T& GetValue() const { return Value.GetValue(); }
	T& GetValue() { return Value.GetValue(); }

	/** The error. Kind is None when IsOk(). */
	const FStarhermitError& GetError() const { return Error; }

	/** Status, request id and headers of the response the value came from. */
	const FStarhermitResponseInfo& GetInfo() const { return Info; }

private:
	TOptional<T> Value;
	FStarhermitError Error;
	FStarhermitResponseInfo Info;
};

template <typename T>
using TStarhermitCallback = TFunction<void(const TStarhermitResult<T>&)>;

/** Shared cancellation state behind a request handle. */
class STARHERMIT_API IStarhermitCancellable
{
public:
	virtual ~IStarhermitCancellable() = default;
	virtual void Cancel() = 0;
	virtual bool IsActive() const = 0;
};

/**
 * Returned by every operation. Cancelling completes the operation with a Cancelled error (its
 * callback still runs, exactly once); letting the handle go does not cancel anything.
 */
class STARHERMIT_API FStarhermitRequestHandle
{
public:
	FStarhermitRequestHandle() = default;
	explicit FStarhermitRequestHandle(TSharedPtr<IStarhermitCancellable> InState) : State(MoveTemp(InState)) {}

	void Cancel() const
	{
		if (State.IsValid()) State->Cancel();
	}

	/** True until the operation has called back. */
	bool IsActive() const { return State.IsValid() && State->IsActive(); }

private:
	TSharedPtr<IStarhermitCancellable> State;
};
