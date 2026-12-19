// Copyright (c) 2026 Starhermit. MIT License.
#include "Core/StarhermitRestClient.h"

#include "Core/StarhermitRedactor.h"
#include "Core/StarhermitText.h"

const TCHAR* FStarhermitHeaders::SdkVersion = TEXT("X-Starhermit-SDK-Version");
const TCHAR* FStarhermitHeaders::IfMatch = TEXT("If-Match");
const TCHAR* FStarhermitHeaders::IfNoneMatch = TEXT("If-None-Match");
const TCHAR* FStarhermitHeaders::ETag = TEXT("ETag");

namespace
{
	const TCHAR* const RequestIdHeaders[] = {
		TEXT("X-Request-Id"), TEXT("X-Correlation-Id"), TEXT("Request-Id"), TEXT("X-Trace-Id"), nullptr};

	FString FindHeader(const TArray<TPair<FString, FString>>& Headers, const FString& Name)
	{
		for (const TPair<FString, FString>& Header : Headers)
			if (Header.Key.Equals(Name, ESearchCase::IgnoreCase)) return Header.Value;
		return FString();
	}

	FString ReadRequestId(const TArray<TPair<FString, FString>>& Headers)
	{
		for (const TCHAR* const* Name = RequestIdHeaders; *Name; ++Name)
		{
			const FString Value = FindHeader(Headers, *Name);
			if (!Value.IsEmpty()) return Value;
		}
		return FString();
	}

	bool IsMethodIdempotent(const FString& Method)
	{
		return Method.Equals(TEXT("GET"), ESearchCase::IgnoreCase) || Method.Equals(TEXT("PUT"), ESearchCase::IgnoreCase) ||
			Method.Equals(TEXT("DELETE"), ESearchCase::IgnoreCase) || Method.Equals(TEXT("HEAD"), ESearchCase::IgnoreCase);
	}

	/** [a-z]+(_[a-z0-9]+)* - letters first, so a hex or base64 token can never pass for an error code. */
	bool IsErrorCodeIdentifier(const FString& Value)
	{
		if (Value.IsEmpty() || Value.Len() > 64) return false;
		if (Value[0] < 'a' || Value[0] > 'z') return false;
		bool bAfterUnderscore = false;
		for (int32 I = 0; I < Value.Len(); ++I)
		{
			const TCHAR C = Value[I];
			if (C == '_')
			{
				if (bAfterUnderscore || I == Value.Len() - 1) return false;
				bAfterUnderscore = true;
				continue;
			}
			const bool bLower = C >= 'a' && C <= 'z';
			const bool bDigit = C >= '0' && C <= '9';
			if (!bLower && !(bDigit && I > 0)) return false;
			bAfterUnderscore = false;
		}
		return true;
	}

	FString ReasonPhrase(int32 Status)
	{
		switch (Status)
		{
		case 400: return TEXT("bad request");
		case 401: return TEXT("authentication required");
		case 402: return TEXT("payment or entitlement required");
		case 403: return TEXT("forbidden");
		case 404: return TEXT("not found");
		case 409: return TEXT("conflict");
		case 412: return TEXT("precondition failed");
		case 413: return TEXT("payload too large");
		case 422: return TEXT("validation failed");
		case 429: return TEXT("rate limited");
		case 500: return TEXT("server error");
		case 502: return TEXT("bad gateway");
		case 503: return TEXT("service unavailable");
		case 504: return TEXT("gateway timeout");
		case 507: return TEXT("storage quota exceeded");
		default: return TEXT("request failed");
		}
	}
}

// -----------------------------------------------------------------------------------------------
// FStarhermitRequest
// -----------------------------------------------------------------------------------------------

FStarhermitRequest FStarhermitRequest::Make(const TCHAR* InOperationId, const TCHAR* InMethod, const TCHAR* PathTemplate, const TArray<FString>& PathArgs)
{
	FStarhermitRequest Request;
	Request.OperationId = InOperationId;
	Request.Method = InMethod;
	Request.bIdempotent = IsMethodIdempotent(Request.Method);

	const FString Template(PathTemplate);
	int32 ArgIndex = 0;
	for (int32 I = 0; I < Template.Len(); ++I)
	{
		const TCHAR C = Template[I];
		if (C != '{')
		{
			Request.Path.AppendChar(C);
			continue;
		}
		int32 Close = I + 1;
		while (Close < Template.Len() && Template[Close] != '}') ++Close;
		checkf(ArgIndex < PathArgs.Num(), TEXT("Route template has more placeholders than arguments."));
		Request.Path.Append(FStarhermitText::UrlEncode(ArgIndex < PathArgs.Num() ? PathArgs[ArgIndex] : FString()));
		++ArgIndex;
		I = Close;
	}
	checkf(ArgIndex == PathArgs.Num(), TEXT("Route template has fewer placeholders than arguments."));
	return Request;
}

FStarhermitRequest& FStarhermitRequest::AddQuery(const TCHAR* Name, const FString& Value)
{
	Query.Emplace(FString(Name), Value);
	return *this;
}

FStarhermitRequest& FStarhermitRequest::AddQuery(const TCHAR* Name, const TCHAR* Value)
{
	return AddQuery(Name, FString(Value));
}

FStarhermitRequest& FStarhermitRequest::AddQuery(const TCHAR* Name, int32 Value)
{
	return AddQuery(Name, FStarhermitText::FromInt64(Value));
}

FStarhermitRequest& FStarhermitRequest::AddQuery(const TCHAR* Name, int64 Value)
{
	return AddQuery(Name, FStarhermitText::FromInt64(Value));
}

FStarhermitRequest& FStarhermitRequest::AddQuery(const TCHAR* Name, bool bValue)
{
	return AddQuery(Name, FString(bValue ? TEXT("true") : TEXT("false")));
}

FStarhermitRequest& FStarhermitRequest::AddQuery(const TCHAR* Name, double Value)
{
	return AddQuery(Name, FStarhermitText::FromDouble(Value));
}

FStarhermitRequest& FStarhermitRequest::AddQuery(const TCHAR* Name, const FDateTime& Value)
{
	return AddQuery(Name, FStarhermitText::ToIso8601(Value));
}

FStarhermitRequest& FStarhermitRequest::AddQueryList(const TCHAR* Name, const TArray<FString>& Values)
{
	for (const FString& Value : Values) AddQuery(Name, Value);
	return *this;
}

FStarhermitRequest& FStarhermitRequest::AddQueryIfNotEmpty(const TCHAR* Name, const FString& Value)
{
	if (!Value.IsEmpty()) AddQuery(Name, Value);
	return *this;
}

FStarhermitRequest& FStarhermitRequest::SetHeader(const FString& Name, const FString& Value)
{
	Headers.RemoveAll([&Name](const TPair<FString, FString>& Header) { return Header.Key.Equals(Name, ESearchCase::IgnoreCase); });
	Headers.Emplace(Name, Value);
	return *this;
}

FStarhermitRequest& FStarhermitRequest::SetJsonBody(const FString& Json)
{
	Body = FStarhermitText::ToUtf8(Json);
	ContentType = TEXT("application/json; charset=utf-8");
	return *this;
}

FStarhermitRequest& FStarhermitRequest::SetBody(TArray<uint8> Bytes, const FString& InContentType)
{
	Body = MoveTemp(Bytes);
	ContentType = InContentType;
	return *this;
}

FStarhermitRequest& FStarhermitRequest::WithCredential(EStarhermitCredential InCredential)
{
	Credential = InCredential;
	return *this;
}

FStarhermitRequest& FStarhermitRequest::WithGameSlug(const FString& Slug)
{
	GameSlug = Slug;
	return *this;
}

FStarhermitRequest& FStarhermitRequest::AsIdempotent(bool bInIdempotent)
{
	bIdempotent = bInIdempotent;
	return *this;
}

FString FStarhermitApiResponse::GetHeader(const FString& Name) const
{
	return FindHeader(Headers, Name);
}

FStarhermitResponseInfo FStarhermitApiResponse::ToInfo() const
{
	FStarhermitResponseInfo Info;
	Info.Status = Status;
	Info.RequestId = RequestId;
	Info.Headers = Headers;
	return Info;
}

// -----------------------------------------------------------------------------------------------
// The operation: one request's journey through credentials, attempts, refresh and retries
// -----------------------------------------------------------------------------------------------

class FStarhermitRestOperation : public IStarhermitCancellable, public TSharedFromThis<FStarhermitRestOperation>
{
public:
	FStarhermitRestOperation(TSharedRef<FStarhermitRestClient> InClient, FStarhermitRequest InRequest, FStarhermitApiCallback InCallback, FString InAbsoluteUrl)
		: Client(InClient)
		, Request(MoveTemp(InRequest))
		, Callback(MoveTemp(InCallback))
		, AbsoluteUrl(MoveTemp(InAbsoluteUrl))
	{
		Url = AbsoluteUrl.IsEmpty() ? InClient->BuildUrl(Request) : AbsoluteUrl;
		SafeUrl = FStarhermitRedactor::RedactUrl(Url);
		Started = InClient->GetScheduler().NowSeconds();
	}

	void Start() { NextAttempt(); }

	virtual void Cancel() override
	{
		if (bDone) return;
		const TSharedPtr<FStarhermitRestClient> Pinned = Client.Pin();
		if (Pinned.IsValid() && Timer != 0) Pinned->GetScheduler().CancelTimer(Timer);
		Timer = 0;
		if (Call.IsValid()) Call->Cancel();
		Call.Reset();
		FStarhermitError Error = FStarhermitError::Cancelled(Request.OperationId);
		Error.Method = Request.Method;
		Error.Path = SafeUrl;
		Finish(TStarhermitResult<FStarhermitApiResponse>::Failure(MoveTemp(Error)), TEXT("cancelled"), 0);
	}

	virtual bool IsActive() const override { return !bDone; }

private:
	bool IsSigned() const { return !AbsoluteUrl.IsEmpty(); }

	bool UsesAccountSession() const
	{
		return Request.Credential == EStarhermitCredential::Account || Request.Credential == EStarhermitCredential::AccountOptional;
	}

	bool IsReplayable() const { return Request.bIdempotent; }

	void NextAttempt()
	{
		if (bDone) return;
		const TSharedPtr<FStarhermitRestClient> Pinned = Client.Pin();
		if (!Pinned.IsValid()) return;
		++Attempt;

		if (IsSigned())
		{
			Dispatch(FString());
			return;
		}

		const FDateTime Now = Pinned->GetScheduler().UtcNow();
		switch (Request.Credential)
		{
		case EStarhermitCredential::None:
			Dispatch(FString());
			return;

		case EStarhermitCredential::Launch:
		{
			const FString Slug = Request.GameSlug.IsEmpty() ? Pinned->GetOptions().GameSlug : Request.GameSlug;
			const TOptional<FStarhermitScopedToken> Launch = Slug.IsEmpty() ? TOptional<FStarhermitScopedToken>() : Pinned->GetCredentials().GetLaunchToken(Slug, Now);
			if (!Launch.IsSet())
			{
				FailLocally(FStarhermitError::FeatureUnavailable(TEXT("games.launchToken"), FStarhermitFeatureReasons::AdapterNotConfigured,
					Slug.IsEmpty()
						? FString(TEXT("This operation needs a game-scoped launch token, and no game slug is configured."))
						: FString(TEXT("This operation needs a launch token for '")) + Slug + TEXT("'. Mint one with Game(slug).AcquireLaunchToken() first.")));
				return;
			}
			Dispatch(Launch->Token);
			return;
		}

		case EStarhermitCredential::Server:
		{
			const TOptional<FStarhermitScopedToken> Server = Pinned->GetCredentials().GetServerToken(Now);
			if (!Server.IsSet())
			{
				FailLocally(FStarhermitError::FeatureUnavailable(TEXT("games.serverToken"), FStarhermitFeatureReasons::AdapterNotConfigured,
					TEXT("This operation needs a dedicated-server token. Exchange the deployment's refresh key with GameServer().Authenticate() first.")));
				return;
			}
			Dispatch(Server->Token);
			return;
		}

		case EStarhermitCredential::Account:
		case EStarhermitCredential::AccountOptional:
		{
			TWeakPtr<FStarhermitRestOperation> Weak(AsShared());
			const bool bRequired = Request.Credential == EStarhermitCredential::Account;
			Pinned->GetSessions().AcquireAccessToken([Weak, bRequired](const FString& Token)
			{
				const TSharedPtr<FStarhermitRestOperation> Self = Weak.Pin();
				if (!Self.IsValid() || Self->bDone) return;
				if (Token.IsEmpty() && bRequired)
				{
					FStarhermitError Error;
					Error.Kind = EStarhermitErrorKind::Api;
					Error.Status = 401;
					Error.FeatureReason = FStarhermitFeatureReasons::NotSignedIn;
					Error.Message = TEXT("This operation needs a signed-in account; no session is loaded.");
					Self->FailLocally(MoveTemp(Error));
					return;
				}
				Self->Dispatch(Token);
			});
			return;
		}
		}
	}

	void FailLocally(FStarhermitError Error)
	{
		Error.OperationId = Request.OperationId;
		Error.Method = Request.Method;
		Error.Path = SafeUrl;
		Finish(TStarhermitResult<FStarhermitApiResponse>::Failure(MoveTemp(Error)), TEXT("local_error"), 0);
	}

	void Dispatch(const FString& Token)
	{
		const TSharedPtr<FStarhermitRestClient> Pinned = Client.Pin();
		if (!Pinned.IsValid() || bDone) return;

		FStarhermitHttpRequest Http;
		Http.Method = Request.Method;
		Http.Url = Url;
		Http.Body = Request.Body;
		Http.TimeoutSeconds = Request.TimeoutSeconds > 0 ? Request.TimeoutSeconds : Pinned->GetOptions().RequestTimeoutSeconds;
		Http.Headers.Emplace(FString(TEXT("User-Agent")), Pinned->GetUserAgent());
		if (!IsSigned())
		{
			Http.Headers.Emplace(FString(TEXT("Accept")), FString(TEXT("application/json")));
			Http.Headers.Emplace(FString(FStarhermitHeaders::SdkVersion), FString(STARHERMIT_SDK_VERSION));
		}
		for (const TPair<FString, FString>& Header : Request.Headers)
			Http.Headers.Add(Header);
		if (!Request.ContentType.IsEmpty())
			Http.Headers.Emplace(FString(TEXT("Content-Type")), Request.ContentType);
		if (!Token.IsEmpty())
			Http.Headers.Emplace(FString(TEXT("Authorization")), FString(TEXT("Bearer ")) + Token);
		SpentToken = Token;

		TWeakPtr<FStarhermitRestOperation> Weak(AsShared());
		Call = Pinned->Options.Transport->Send(Http, [Weak](const FStarhermitHttpResponse& Response)
		{
			const TSharedPtr<FStarhermitRestOperation> Self = Weak.Pin();
			if (Self.IsValid()) Self->OnResponse(Response);
		});
	}

	void ScheduleRetry(double Delay, const FString& Why)
	{
		const TSharedPtr<FStarhermitRestClient> Pinned = Client.Pin();
		if (!Pinned.IsValid()) return;
		++Retries;
		Pinned->NoteRetry();
		Pinned->Log(EStarhermitLogLevel::Warning, Request.Method + TEXT(" ") + SafeUrl + TEXT(" ") + Why + TEXT("; retrying in ") +
			FStarhermitText::FromInt64(static_cast<int64>(Delay * 1000.0)) + TEXT("ms."));
		TWeakPtr<FStarhermitRestOperation> Weak(AsShared());
		Timer = Pinned->GetScheduler().Schedule(Delay, [Weak]()
		{
			const TSharedPtr<FStarhermitRestOperation> Self = Weak.Pin();
			if (!Self.IsValid()) return;
			Self->Timer = 0;
			Self->NextAttempt();
		});
	}

	void OnResponse(const FStarhermitHttpResponse& Response)
	{
		if (bDone) return;
		Call.Reset();
		const TSharedPtr<FStarhermitRestClient> Pinned = Client.Pin();
		if (!Pinned.IsValid()) return;
		const FStarhermitOptions& Options = Pinned->GetOptions();

		if (!Response.HasStatus())
		{
			FStarhermitAttemptOutcome Outcome;
			Outcome.bTransportFailed = true;
			Outcome.bTimedOut = Response.bTimedOut;
			Outcome.bReplayable = IsReplayable() && !IsSigned();
			double Delay;
			if (FStarhermitRetryPolicy::ShouldRetry(Options.Retry, Attempt, Outcome, Pinned->GetRandom(), Pinned->GetRetryBudget(), Pinned->GetScheduler().NowSeconds(), Delay))
			{
				ScheduleRetry(Delay, Response.bTimedOut ? FString(TEXT("timed out")) : FString(TEXT("failed (transport)")));
				return;
			}
			FStarhermitError Error = FStarhermitError::Make(
				Response.bTimedOut ? EStarhermitErrorKind::Timeout : EStarhermitErrorKind::Transport,
				Response.bTimedOut
					? FString(TEXT("The request timed out."))
					: (FString(TEXT("The request could not reach the API")) + (Response.TransportError.IsEmpty() ? FString() : FString(TEXT(": ")) + Response.TransportError) + TEXT(".")));
			Error.OperationId = Request.OperationId;
			Error.Method = Request.Method;
			Error.Path = SafeUrl;
			Finish(TStarhermitResult<FStarhermitApiResponse>::Failure(MoveTemp(Error)), Response.bTimedOut ? TEXT("timeout") : TEXT("transport_error"), 0);
			return;
		}

		const FString RequestId = ReadRequestId(Response.Headers);
		const int32 Status = Response.Status;

		// A 304 answers only a request that sent a validator; anywhere else it is a response the
		// request cannot use, and is reported like any other.
		if ((Status >= 200 && Status < 300) || (Status == 304 && Request.bAcceptsNotModified))
		{
			FStarhermitApiResponse Api;
			Api.Status = Status;
			Api.Headers = Response.Headers;
			Api.Body = Response.Body;
			Api.RequestId = RequestId;
			Pinned->Log(EStarhermitLogLevel::Verbose, Request.Method + TEXT(" ") + SafeUrl + TEXT(" -> ") + FStarhermitText::FromInt64(Status));
			Finish(TStarhermitResult<FStarhermitApiResponse>::Success(MoveTemp(Api)), TEXT("success"), Status / 100, RequestId);
			return;
		}

		if (Status == 401 && !bRefreshed && !IsSigned() && UsesAccountSession() && !SpentToken.IsEmpty())
		{
			// Keep the server's own account of the refusal: if the refresh fails, the caller sees
			// what the API said rather than a message the SDK made up.
			FStarhermitError Unauthorized = FStarhermitRestClient::MakeApiError(Status, Response.Headers, Response.Body, Request.Method, SafeUrl,
				Request.OperationId, Pinned->GetScheduler().UtcNow(), Options.MaxDiagnosticBodyCharacters);
			Unauthorized.RequestId = RequestId.IsEmpty() ? Unauthorized.RequestId : RequestId;
			bRefreshed = true;
			Pinned->NoteRefresh();
			TWeakPtr<FStarhermitRestOperation> Weak(AsShared());
			Pinned->GetSessions().TryRefresh(SpentToken, [Weak, Unauthorized](bool bOk)
			{
				const TSharedPtr<FStarhermitRestOperation> Self = Weak.Pin();
				if (!Self.IsValid() || Self->bDone) return;
				const TSharedPtr<FStarhermitRestClient> Owner = Self->Client.Pin();
				if (bOk)
				{
					if (Owner.IsValid()) Owner->Log(EStarhermitLogLevel::Info, Self->Request.Method + TEXT(" ") + Self->SafeUrl + TEXT(" -> 401; session refreshed, replaying once."));
					Self->NextAttempt();
					return;
				}
				FStarhermitError Error = Unauthorized;
				if (Error.Message.IsEmpty()) Error.Message = TEXT("The session is no longer valid.");
				Self->Finish(TStarhermitResult<FStarhermitApiResponse>::Failure(MoveTemp(Error)), TEXT("api_error"), 4, Unauthorized.RequestId);
			});
			return;
		}

		const TOptional<double> RetryAfter = FStarhermitRetryPolicy::ParseRetryAfter(FindHeader(Response.Headers, TEXT("Retry-After")), Pinned->GetScheduler().UtcNow());
		FStarhermitAttemptOutcome Outcome;
		Outcome.Status = Status;
		Outcome.bReplayable = IsReplayable() && !IsSigned();
		Outcome.RetryAfterSeconds = RetryAfter;
		double Delay;
		if (FStarhermitRetryPolicy::ShouldRetry(Options.Retry, Attempt, Outcome, Pinned->GetRandom(), Pinned->GetRetryBudget(), Pinned->GetScheduler().NowSeconds(), Delay))
		{
			ScheduleRetry(Delay, FString(TEXT("-> ")) + FStarhermitText::FromInt64(Status));
			return;
		}

		FStarhermitError Error = FStarhermitRestClient::MakeApiError(Status, Response.Headers, Response.Body, Request.Method, SafeUrl,
			Request.OperationId, Pinned->GetScheduler().UtcNow(), Options.MaxDiagnosticBodyCharacters);
		if (Error.RequestId.IsEmpty()) Error.RequestId = RequestId;
		Finish(TStarhermitResult<FStarhermitApiResponse>::Failure(MoveTemp(Error)), TEXT("api_error"), Status / 100, RequestId);
	}

	void Finish(TStarhermitResult<FStarhermitApiResponse> Result, const TCHAR* Outcome, int32 StatusFamily, const FString& RequestId = FString())
	{
		if (bDone) return;
		bDone = true;
		const TSharedPtr<FStarhermitRestClient> Pinned = Client.Pin();
		if (Pinned.IsValid())
		{
			if (Result.IsError() && !Result.GetError().IsCancelled())
			{
				Pinned->NoteError(Request.OperationId + TEXT(": ") + Result.GetError().ToString());
				Pinned->Log(EStarhermitLogLevel::Warning, Result.GetError().ToString());
			}
			FStarhermitTelemetryEvent Event;
			Event.Name = TEXT("rest.request");
			Event.OperationId = Request.OperationId;
			Event.DurationSeconds = Pinned->GetScheduler().NowSeconds() - Started;
			Event.StatusFamily = StatusFamily;
			Event.Retries = Retries;
			Event.RequestId = RequestId;
			Event.Outcome = Outcome;
			Pinned->RecordTelemetry(Event);
			Pinned->Untrack(this);
		}

		// Keep this operation alive for the duration of the callback even though the client no
		// longer tracks it.
		const TSharedRef<FStarhermitRestOperation> Keep = AsShared();
		FStarhermitApiCallback Done = MoveTemp(Callback);
		Callback = nullptr;
		if (Done) Done(Result);
	}

	TWeakPtr<FStarhermitRestClient> Client;
	FStarhermitRequest Request;
	FStarhermitApiCallback Callback;
	FString AbsoluteUrl;
	FString Url;
	FString SafeUrl;
	FString SpentToken;
	TSharedPtr<IStarhermitHttpCall> Call;
	uint64 Timer = 0;
	double Started = 0;
	int32 Attempt = 0;
	int32 Retries = 0;
	bool bRefreshed = false;
	bool bDone = false;
};

// -----------------------------------------------------------------------------------------------
// FStarhermitRestClient
// -----------------------------------------------------------------------------------------------

FStarhermitRestClient::FStarhermitRestClient(
	const FStarhermitOptions& InOptions,
	TSharedRef<FStarhermitSessionManager> InSessions,
	TSharedRef<FStarhermitScopedCredentials> InCredentials)
	: Options(InOptions)
	, Sessions(MoveTemp(InSessions))
	, Credentials(MoveTemp(InCredentials))
	, Budget(InOptions.Retry.BudgetCapacity, InOptions.Retry.BudgetRefillPerSecond)
{
	check(Options.Transport.IsValid());
	check(Options.Scheduler.IsValid());
	if (!Options.ApiBaseUrl.EndsWith(TEXT("/"))) Options.ApiBaseUrl.AppendChar('/');
	UserAgent = FString(TEXT("Starhermit-Unreal-SDK/")) + STARHERMIT_SDK_VERSION;
	if (!Options.UserAgentSuffix.IsEmpty()) UserAgent += FString(TEXT(" ")) + Options.UserAgentSuffix;
}

FStarhermitRequestHandle FStarhermitRestClient::Send(FStarhermitRequest Request, FStarhermitApiCallback OnComplete)
{
	TSharedRef<FStarhermitRestOperation> Operation = MakeShared<FStarhermitRestOperation>(AsShared(), MoveTemp(Request), MoveTemp(OnComplete), FString());
	Track(Operation);
	Operation->Start();
	return FStarhermitRequestHandle(Operation);
}

FStarhermitRequestHandle FStarhermitRestClient::SendSigned(const FString& Method, const FString& Url, TArray<TPair<FString, FString>> Headers, TArray<uint8> Body, FStarhermitApiCallback OnComplete)
{
	FStarhermitRequest Request;
	Request.OperationId = TEXT("storage.signed");
	Request.Method = Method;
	Request.Credential = EStarhermitCredential::None;
	Request.Headers = MoveTemp(Headers);
	Request.Body = MoveTemp(Body);
	TSharedRef<FStarhermitRestOperation> Operation = MakeShared<FStarhermitRestOperation>(AsShared(), MoveTemp(Request), MoveTemp(OnComplete), Url);
	Track(Operation);
	Operation->Start();
	return FStarhermitRequestHandle(Operation);
}

FString FStarhermitRestClient::BuildUrl(const FStarhermitRequest& Request) const
{
	FString Url = Options.ApiBaseUrl;
	Url.Append(Request.Path.StartsWith(TEXT("/")) ? Request.Path.RightChop(1) : Request.Path);
	for (int32 I = 0; I < Request.Query.Num(); ++I)
	{
		Url.AppendChar(I == 0 ? '?' : '&');
		Url.Append(FStarhermitText::UrlEncode(Request.Query[I].Key));
		Url.AppendChar('=');
		Url.Append(FStarhermitText::UrlEncode(Request.Query[I].Value));
	}
	return Url;
}

void FStarhermitRestClient::CancelAll()
{
	TArray<TSharedRef<IStarhermitCancellable>> Snapshot = InFlight;
	for (const TSharedRef<IStarhermitCancellable>& Operation : Snapshot)
		Operation->Cancel();
}

void FStarhermitRestClient::Track(const TSharedRef<IStarhermitCancellable>& Operation)
{
	InFlight.Add(Operation);
	Diagnostics.InFlight = InFlight.Num();
}

void FStarhermitRestClient::Untrack(const IStarhermitCancellable* Operation)
{
	InFlight.RemoveAll([Operation](const TSharedRef<IStarhermitCancellable>& Tracked) { return &Tracked.Get() == Operation; });
	Diagnostics.InFlight = InFlight.Num();
}

void FStarhermitRestClient::Log(EStarhermitLogLevel Level, const FString& Message) const
{
	if (!Options.Logger.IsValid() || Level < Options.LogLevel) return;
	Options.Logger->Log(Level, Message);
}

void FStarhermitRestClient::RecordTelemetry(const FStarhermitTelemetryEvent& Event) const
{
	if (Options.Telemetry.IsValid()) Options.Telemetry->Record(Event);
}

FStarhermitError FStarhermitRestClient::MakeApiError(
	int32 Status,
	const TArray<TPair<FString, FString>>& Headers,
	const TArray<uint8>& Body,
	const FString& Method,
	const FString& SafeUrl,
	const FString& OperationId,
	const FDateTime& UtcNow,
	int32 MaxBodyCharacters)
{
	FStarhermitError Error;
	Error.Kind = EStarhermitErrorKind::Api;
	Error.Status = Status;
	Error.Method = Method;
	Error.Path = SafeUrl;
	Error.OperationId = OperationId;
	Error.RequestId = ReadRequestId(Headers);

	const TOptional<double> RetryAfter = FStarhermitRetryPolicy::ParseRetryAfter(FindHeader(Headers, TEXT("Retry-After")), UtcNow);
	if (RetryAfter.IsSet()) Error.RetryAfterSeconds = RetryAfter.GetValue();
	if (Status == 412) Error.CurrentETag = FindHeader(Headers, FStarhermitHeaders::ETag);

	const FString RawBody = FStarhermitText::FromUtf8(Body);
	Error.Body = FStarhermitRedactor::RedactBody(RawBody, MaxBodyCharacters);

	FStarhermitJsonValue Json;
	if (FStarhermitJsonValue::Parse(RawBody, Json) && Json.IsObject())
	{
		const FStarhermitJsonValue& Prose = Json[TEXT("error")];
		if (Prose.IsString())
		{
			Error.Message = Prose.AsString();
			// The v1 API mostly writes prose here; a single snake_case token is a code.
			if (IsErrorCodeIdentifier(Error.Message)) Error.ErrorCode = Error.Message;
		}
		// "code" is redacted by name everywhere (OAuth authorization codes travel under it), so the
		// API's own error code is read from the raw body, and only when it has an error code's shape.
		const FStarhermitJsonValue& Code = Json[TEXT("code")];
		if (Code.IsString() && IsErrorCodeIdentifier(Code.AsString())) Error.ErrorCode = Code.AsString();

		if (Error.Message.IsEmpty())
		{
			if (Json[TEXT("detail")].IsString()) Error.Message = Json[TEXT("detail")].AsString();
			else if (Json[TEXT("title")].IsString()) Error.Message = Json[TEXT("title")].AsString();
			else if (Json[TEXT("message")].IsString()) Error.Message = Json[TEXT("message")].AsString();
		}

		int64 Number;
		if (Json[TEXT("limit")].IsNumber() && Json[TEXT("limit")].TryGetInt64(Number)) Error.Limit = Number;
		if (Json[TEXT("used")].IsNumber() && Json[TEXT("used")].TryGetInt64(Number)) Error.Used = Number;
		if (Json[TEXT("price")].IsNumber() && Json[TEXT("price")].TryGetInt64(Number)) Error.Price = Number;
		Error.LimitKey = Json[TEXT("limitKey")].AsString();
		if (Error.CurrentETag.IsEmpty()) Error.CurrentETag = Json[TEXT("etag")].AsString();
		if (Error.RequestId.IsEmpty()) Error.RequestId = Json[TEXT("traceId")].AsString();
		if (Error.RetryAfterSeconds < 0 && Json[TEXT("retryAfterSeconds")].IsNumber())
			Error.RetryAfterSeconds = Json[TEXT("retryAfterSeconds")].AsDouble();

		for (const FStarhermitJsonValue::FMember& Field : Json[TEXT("errors")].GetMembers())
		{
			TArray<FString> Messages;
			if (Field.Value.IsString()) Messages.Add(Field.Value.AsString());
			for (const FStarhermitJsonValue& Item : Field.Value.GetItems())
				if (Item.IsString()) Messages.Add(Item.AsString());
			Error.ValidationErrors.Add(Field.Key, MoveTemp(Messages));
		}
	}

	if (Error.Message.IsEmpty()) Error.Message = ReasonPhrase(Status);
	return Error;
}

// -----------------------------------------------------------------------------------------------
// Options and error helpers
// -----------------------------------------------------------------------------------------------

FString FStarhermitOptions::ResolveWebSocketBaseUrl() const
{
	FString Base = WebSocketBaseUrl;
	if (Base.IsEmpty())
	{
		// https://host/api/v1/ -> wss://host/ws/v1/
		FString Api = ApiBaseUrl;
		if (Api.StartsWith(TEXT("https://"))) Base = FString(TEXT("wss://")) + Api.RightChop(8);
		else if (Api.StartsWith(TEXT("http://"))) Base = FString(TEXT("ws://")) + Api.RightChop(7);
		else Base = Api;
		const int32 ApiIndex = Base.Find(TEXT("/api/"), ESearchCase::IgnoreCase, ESearchDir::FromEnd);
		if (ApiIndex != INDEX_NONE) Base = Base.Left(ApiIndex) + TEXT("/ws/v1/");
	}
	if (!Base.EndsWith(TEXT("/"))) Base.AppendChar('/');
	return Base;
}

FString FStarhermitOptions::Validate() const
{
	if (ApiBaseUrl.IsEmpty()) return TEXT("ApiBaseUrl is required.");
	const bool bSecureApi = ApiBaseUrl.StartsWith(TEXT("https://"));
	const FString Ws = ResolveWebSocketBaseUrl();
	const bool bSecureWs = Ws.StartsWith(TEXT("wss://"));
	if ((!bSecureApi || !bSecureWs) && !bAllowInsecureTransport)
		return TEXT("The API address is not https/wss. Set bAllowInsecureTransport for a development endpoint.");
	if (RequestTimeoutSeconds <= 0 || ConnectTimeoutSeconds <= 0) return TEXT("Timeouts must be positive.");
	if (Retry.MaxAttempts < 1) return TEXT("Retry.MaxAttempts must be at least 1.");
	return FString();
}

FString FStarhermitHttpResponse::GetHeader(const FString& Name) const
{
	return FindHeader(Headers, Name);
}

FString FStarhermitResponseInfo::GetHeader(const FString& Name) const
{
	return FindHeader(Headers, Name);
}

const TCHAR* FStarhermitFeatureReasons::AdapterNotConfigured = TEXT("adapter_not_configured");
const TCHAR* FStarhermitFeatureReasons::NotSignedIn = TEXT("not_signed_in");
const TCHAR* FStarhermitFeatureReasons::NotBuilt = TEXT("not_built");

FString FStarhermitError::ToString() const
{
	switch (Kind)
	{
	case EStarhermitErrorKind::None:
		return TEXT("No error");
	case EStarhermitErrorKind::Api:
	{
		FString Text = FString(TEXT("Starhermit API returned ")) + FStarhermitText::FromInt64(Status) + TEXT(": ") + Message;
		if (!Method.IsEmpty() || !Path.IsEmpty()) Text += FString(TEXT(" (")) + Method + TEXT(" ") + Path + TEXT(")");
		if (!RequestId.IsEmpty()) Text += FString(TEXT(" [request ")) + RequestId + TEXT("]");
		return Text;
	}
	default:
	{
		FString Text = FString(TEXT("Starhermit ")) + OperationId + (OperationId.IsEmpty() ? TEXT("") : TEXT(" ")) + TEXT("failed: ") + Message;
		return Text;
	}
	}
}

FStarhermitError FStarhermitError::Make(EStarhermitErrorKind InKind, const FString& InMessage)
{
	FStarhermitError Error;
	Error.Kind = InKind;
	Error.Message = InMessage;
	return Error;
}

FStarhermitError FStarhermitError::Cancelled(const FString& InOperationId)
{
	FStarhermitError Error = Make(EStarhermitErrorKind::Cancelled, TEXT("The operation was cancelled."));
	Error.OperationId = InOperationId;
	return Error;
}

FStarhermitError FStarhermitError::FeatureUnavailable(const FString& Feature, const FString& Reason, const FString& InMessage)
{
	FStarhermitError Error = Make(EStarhermitErrorKind::FeatureUnavailable, InMessage);
	Error.OperationId = Feature;
	Error.FeatureReason = Reason;
	return Error;
}

bool FStarhermitMemoryTokenStore::Load(FStarhermitStoredSession& Out)
{
	if (!Stored.IsSet()) return false;
	Out = Stored.GetValue();
	return true;
}

void FStarhermitMemoryTokenStore::Save(const FStarhermitStoredSession& Session)
{
	Stored = Session;
}

void FStarhermitMemoryTokenStore::Clear()
{
	Stored.Reset();
}
