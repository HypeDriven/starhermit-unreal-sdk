// Copyright (c) 2026 Starhermit. MIT License.
#pragma once

#include "CoreMinimal.h"
#include "Core/StarhermitOptions.h"
#include "Core/StarhermitRetry.h"
#include "Core/StarhermitSession.h"
#include "Core/StarhermitTypes.h"

/**
 * One API request as an operation describes it. Service clients build these and nothing else:
 * every decision about credentials, refresh, retries and errors is made by FStarhermitRestClient.
 */
struct STARHERMIT_API FStarhermitRequest
{
	/** "area.operation", e.g. "games.getInfo". Appears in errors, logs and telemetry. */
	FString OperationId;
	FString Method;
	/** Path relative to the API base, already escaped, without a leading slash. */
	FString Path;
	TArray<TPair<FString, FString>> Query;
	TArray<TPair<FString, FString>> Headers;
	TArray<uint8> Body;
	FString ContentType;
	EStarhermitCredential Credential = EStarhermitCredential::Account;
	/** The game whose launch token a Launch-credential request carries. */
	FString GameSlug;
	/** Safe to send twice. GET, PUT, DELETE and HEAD are; a POST opts in. */
	bool bIdempotent = false;
	/** A 304 is a valid answer (the request sent If-None-Match). */
	bool bAcceptsNotModified = false;
	/** Overrides the options' request timeout when positive. */
	double TimeoutSeconds = 0;

	/**
	 * Builds a request from a route template. Each "{name}" placeholder is replaced, in order, by
	 * the matching argument, URL-escaped. The coverage tool reads the template literal from this call,
	 * so keep the operation id, method and template as literals at the call site.
	 */
	static FStarhermitRequest Make(const TCHAR* InOperationId, const TCHAR* InMethod, const TCHAR* PathTemplate, const TArray<FString>& PathArgs = TArray<FString>());

	FStarhermitRequest& AddQuery(const TCHAR* Name, const FString& Value);
	FStarhermitRequest& AddQuery(const TCHAR* Name, const TCHAR* Value);
	FStarhermitRequest& AddQuery(const TCHAR* Name, int32 Value);
	FStarhermitRequest& AddQuery(const TCHAR* Name, int64 Value);
	FStarhermitRequest& AddQuery(const TCHAR* Name, bool bValue);
	FStarhermitRequest& AddQuery(const TCHAR* Name, double Value);
	FStarhermitRequest& AddQuery(const TCHAR* Name, const FDateTime& Value);

	/** Adds the parameter only when the optional is set. */
	template <typename T>
	FStarhermitRequest& AddQuery(const TCHAR* Name, const TOptional<T>& Value)
	{
		if (Value.IsSet()) AddQuery(Name, Value.GetValue());
		return *this;
	}

	/** Adds one parameter per value (name=a&name=b). */
	FStarhermitRequest& AddQueryList(const TCHAR* Name, const TArray<FString>& Values);

	/** Adds the string only when non-empty. */
	FStarhermitRequest& AddQueryIfNotEmpty(const TCHAR* Name, const FString& Value);

	FStarhermitRequest& SetHeader(const FString& Name, const FString& Value);
	FStarhermitRequest& SetJsonBody(const FString& Json);
	FStarhermitRequest& SetBody(TArray<uint8> Bytes, const FString& InContentType);
	FStarhermitRequest& WithCredential(EStarhermitCredential InCredential);
	FStarhermitRequest& WithGameSlug(const FString& Slug);
	FStarhermitRequest& AsIdempotent(bool bInIdempotent = true);
};

/** A successful (or accepted 304) response. */
struct STARHERMIT_API FStarhermitApiResponse
{
	int32 Status = 0;
	TArray<TPair<FString, FString>> Headers;
	TArray<uint8> Body;
	FString RequestId;

	FString GetHeader(const FString& Name) const;
	FStarhermitResponseInfo ToInfo() const;
};

using FStarhermitApiCallback = TFunction<void(const TStarhermitResult<FStarhermitApiResponse>&)>;

/** Counters for diagnostics. */
struct STARHERMIT_API FStarhermitRestDiagnostics
{
	int32 InFlight = 0;
	int32 RetriesSpent = 0;
	int32 RefreshesTriggered = 0;
	FString LastError;
};

/**
 * The request pipeline. It owns credential selection, the single coordinated refresh, retry
 * eligibility, error typing, redaction and telemetry for every operation.
 *
 * A 401 on an account request buys exactly one coordinated refresh and one replay; a second would
 * mean the refreshed token is refused too, and repeating it only burns the refresh-token family.
 */
class STARHERMIT_API FStarhermitRestClient : public TSharedFromThis<FStarhermitRestClient>
{
public:
	FStarhermitRestClient(
		const FStarhermitOptions& InOptions,
		TSharedRef<FStarhermitSessionManager> InSessions,
		TSharedRef<FStarhermitScopedCredentials> InCredentials);

	/** Sends a request through the pipeline. OnComplete runs exactly once. */
	FStarhermitRequestHandle Send(FStarhermitRequest Request, FStarhermitApiCallback OnComplete);

	/**
	 * Sends to an absolute pre-signed URL (a storage target the API handed out). No credential, no
	 * SDK headers beyond the User-Agent, no retries: the URL itself is the authorization.
	 */
	FStarhermitRequestHandle SendSigned(const FString& Method, const FString& Url, TArray<TPair<FString, FString>> Headers, TArray<uint8> Body, FStarhermitApiCallback OnComplete);

	/** The absolute URL a request goes to (unredacted - do not log it). */
	FString BuildUrl(const FStarhermitRequest& Request) const;

	/** Cancels every operation in flight; each calls back with a Cancelled error. */
	void CancelAll();

	const FStarhermitOptions& GetOptions() const { return Options; }
	IStarhermitScheduler& GetScheduler() const { return *Options.Scheduler; }
	FStarhermitSessionManager& GetSessions() const { return *Sessions; }
	TSharedRef<FStarhermitSessionManager> GetSessionsRef() const { return Sessions; }
	FStarhermitScopedCredentials& GetCredentials() const { return *Credentials; }
	FStarhermitRetryBudget& GetRetryBudget() { return Budget; }
	FStarhermitRandom& GetRandom() { return Random; }
	const FString& GetUserAgent() const { return UserAgent; }
	FStarhermitRestDiagnostics GetDiagnostics() const { return Diagnostics; }

	void Log(EStarhermitLogLevel Level, const FString& Message) const;
	void RecordTelemetry(const FStarhermitTelemetryEvent& Event) const;

	/** Builds the typed error for a refused response. Public for the socket layer and tests. */
	static FStarhermitError MakeApiError(
		int32 Status,
		const TArray<TPair<FString, FString>>& Headers,
		const TArray<uint8>& Body,
		const FString& Method,
		const FString& SafeUrl,
		const FString& OperationId,
		const FDateTime& UtcNow,
		int32 MaxBodyCharacters);

private:
	friend class FStarhermitRestOperation;

	void Track(const TSharedRef<IStarhermitCancellable>& Operation);
	void Untrack(const IStarhermitCancellable* Operation);
	void NoteRetry() { ++Diagnostics.RetriesSpent; }
	void NoteRefresh() { ++Diagnostics.RefreshesTriggered; }
	void NoteError(const FString& Error) { Diagnostics.LastError = Error; }

	FStarhermitOptions Options;
	TSharedRef<FStarhermitSessionManager> Sessions;
	TSharedRef<FStarhermitScopedCredentials> Credentials;
	FStarhermitRetryBudget Budget;
	FStarhermitRandom Random;
	FString UserAgent;
	FStarhermitRestDiagnostics Diagnostics;
	TArray<TSharedRef<IStarhermitCancellable>> InFlight;
};

/** Header the SDK uses to tell the server its version. */
struct STARHERMIT_API FStarhermitHeaders
{
	static const TCHAR* SdkVersion;
	static const TCHAR* IfMatch;
	static const TCHAR* IfNoneMatch;
	static const TCHAR* ETag;
};
