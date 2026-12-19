#include "TestFramework.h"
#include "Fakes.h"

#include "Core/StarhermitRestClient.h"
#include "Core/StarhermitService.h"
#include "Core/StarhermitSession.h"

namespace
{
	FString Jwt(int64 Exp, const TCHAR* Sub = TEXT("11111111-1111-1111-1111-111111111111"))
	{
		return MakeJwt(FString(TEXT("{\"sub\":\"")) + Sub + TEXT("\",\"exp\":") + FStarhermitText::FromInt64(Exp) + TEXT(",\"auth_method\":\"public_key\",\"permission\":[\"a\",\"b\"]}"));
	}

	const int64 Future = 4102444800; // 2100-01-01
	const int64 Past = 1600000000;   // 2020

	struct FHarness
	{
		TSharedRef<FFakeTransport> Transport = MakeShared<FFakeTransport>();
		TSharedRef<FFakeScheduler> Scheduler = MakeShared<FFakeScheduler>();
		TSharedRef<FStarhermitMemoryTokenStore> Store = MakeShared<FStarhermitMemoryTokenStore>();
		TSharedRef<FCapturingLogger> Logger = MakeShared<FCapturingLogger>();
		TSharedPtr<FStarhermitSessionManager> Sessions;
		TSharedPtr<FStarhermitScopedCredentials> Credentials;
		TSharedPtr<FStarhermitRestClient> Rest;
		int32 RefreshCalls = 0;

		explicit FHarness(int32 MaxAttempts = 3)
		{
			FStarhermitOptions Options;
			Options.ApiBaseUrl = TEXT("https://api.test/api/v1");
			Options.Transport = Transport;
			Options.Scheduler = Scheduler;
			Options.Logger = Logger;
			Options.LogLevel = EStarhermitLogLevel::Verbose;
			Options.Retry.MaxAttempts = MaxAttempts;
			Sessions = MakeShared<FStarhermitSessionManager>(Store, Scheduler, 60.0).ToSharedPtr();
			Credentials = MakeShared<FStarhermitScopedCredentials>().ToSharedPtr();
			Rest = MakeShared<FStarhermitRestClient>(Options, Sessions.ToSharedRef(), Credentials.ToSharedRef()).ToSharedPtr();
			TWeakPtr<FStarhermitRestClient> WeakRest(Rest);
			Sessions->SetRefreshCall([this, WeakRest](const FString& RefreshToken, FStarhermitSessionManager::FRefreshResult OnDone)
			{
				++RefreshCalls;
				FStarhermitRequest Request = FStarhermitRequest::Make(TEXT("auth.refresh"), TEXT("POST"), TEXT("auth/refresh"));
				Request.WithCredential(EStarhermitCredential::None);
				Request.SetJsonBody(FString(TEXT("{\"refreshToken\":\"")) + RefreshToken + TEXT("\"}"));
				WeakRest.Pin()->Send(MoveTemp(Request), [OnDone](const TStarhermitResult<FStarhermitApiResponse>& Result)
				{
					if (Result.IsError()) { OnDone(TStarhermitResult<FStarhermitSession>::Failure(Result.GetError())); return; }
					FStarhermitJsonValue Json;
					FStarhermitJsonValue::ParseUtf8(Result.GetValue().Body, Json);
					OnDone(TStarhermitResult<FStarhermitSession>::Success(FStarhermitSession(Json[TEXT("accessToken")].AsString(), Json[TEXT("refreshToken")].AsString())));
				});
			});
		}

		void SignIn(int64 Exp = Future, const TCHAR* Refresh = TEXT("refresh-1"))
		{
			Sessions->Set(FStarhermitSession(Jwt(Exp), Refresh));
		}

		TStarhermitResult<FStarhermitApiResponse> Get(const TCHAR* Path, EStarhermitCredential Credential = EStarhermitCredential::Account)
		{
			TOptional<TStarhermitResult<FStarhermitApiResponse>> Out;
			FStarhermitRequest Request = FStarhermitRequest::Make(TEXT("test.get"), TEXT("GET"), Path);
			Request.WithCredential(Credential);
			Rest->Send(MoveTemp(Request), [&Out](const TStarhermitResult<FStarhermitApiResponse>& R) { Out = R; });
			Scheduler->RunAll();
			Transport->Flush();
			check(Out.IsSet());
			return Out.GetValue();
		}
	};

	FString RefreshReply(const TCHAR* Refresh = TEXT("refresh-2"))
	{
		return FString(TEXT("{\"accessToken\":\"")) + Jwt(Future, TEXT("22222222-2222-2222-2222-222222222222")) + TEXT("\",\"refreshToken\":\"") + Refresh + TEXT("\"}");
	}
}

TEST(Pipeline, SendsSdkHeadersAndBearer)
{
	FHarness H;
	H.SignIn();
	H.Transport->Enqueue(FFakeReply::Json(200, TEXT("{}")).Header(TEXT("X-Request-Id"), TEXT("req-1")));
	const auto Result = H.Get(TEXT("me"));
	CHECK(Result.IsOk());
	CHECK_EQ(Result.GetValue().RequestId, TEXT("req-1"));
	CHECK_EQ(H.Transport->Sent[0].Url, TEXT("https://api.test/api/v1/me"));
	CHECK_EQ(H.Transport->Header(0, TEXT("Accept")), TEXT("application/json"));
	CHECK_EQ(H.Transport->Header(0, TEXT("X-Starhermit-SDK-Version")), STARHERMIT_SDK_VERSION);
	CHECK(H.Transport->Header(0, TEXT("User-Agent")).StartsWith(TEXT("Starhermit-Unreal-SDK/")));
	CHECK(H.Transport->Header(0, TEXT("Authorization")).StartsWith(TEXT("Bearer ey")));
}

TEST(Pipeline, RouteTemplateEscapesArgumentsAndQuery)
{
	FStarhermitRequest Request = FStarhermitRequest::Make(TEXT("x.y"), TEXT("GET"), TEXT("games/{slug}/sessions/{id}"), {TEXT("a b/c"), TEXT("1")});
	Request.AddQuery(TEXT("q"), TEXT("x&y")).AddQuery(TEXT("n"), 5).AddQuery(TEXT("b"), true).AddQuery(TEXT("unset"), TOptional<int32>());
	FHarness H;
	CHECK_EQ(H.Rest->BuildUrl(Request), TEXT("https://api.test/api/v1/games/a%20b%2Fc/sessions/1?q=x%26y&n=5&b=true"));
}

TEST(Pipeline, AccountRequestWithoutSessionFailsLocally)
{
	FHarness H;
	const auto Result = H.Get(TEXT("me"));
	CHECK(Result.IsError());
	CHECK(Result.GetError().IsUnauthorized());
	CHECK_EQ(H.Transport->Sent.Num(), 0);
}

TEST(Pipeline, AnonymousRequestCarriesNoCredential)
{
	FHarness H;
	H.SignIn();
	H.Transport->Enqueue(FFakeReply::Json(200, TEXT("{}")));
	CHECK(H.Get(TEXT("time"), EStarhermitCredential::None).IsOk());
	CHECK(H.Transport->Header(0, TEXT("Authorization")).IsEmpty());
}

TEST(Pipeline, ExpiredSessionRefreshesBeforeUse)
{
	FHarness H;
	H.SignIn(Past);
	H.Transport->Route(TEXT("auth/refresh"), FFakeReply::Json(200, RefreshReply()));
	H.Transport->Enqueue(FFakeReply::Json(200, TEXT("{}")));
	CHECK(H.Get(TEXT("me")).IsOk());
	CHECK_EQ(H.RefreshCalls, 1);
	CHECK_EQ(H.Store->Load(*new FStarhermitStoredSession()) ? 1 : 0, 1);
	FStarhermitStoredSession Stored;
	H.Store->Load(Stored);
	CHECK_EQ(Stored.RefreshToken, TEXT("refresh-2"));
	CHECK(H.Transport->BodyText(0).Contains(TEXT("refresh-1"), ESearchCase::CaseSensitive));
}

TEST(Pipeline, UnauthorizedBuysOneRefreshAndOneReplay)
{
	FHarness H;
	H.SignIn();
	H.Transport->Route(TEXT("auth/refresh"), FFakeReply::Json(200, RefreshReply()));
	H.Transport->Enqueue(FFakeReply::Json(401, TEXT("{\"error\":\"expired\"}")));
	H.Transport->Enqueue(FFakeReply::Json(200, TEXT("{\"ok\":true}")));
	const auto Result = H.Get(TEXT("me"));
	CHECK(Result.IsOk());
	CHECK_EQ(H.RefreshCalls, 1);
	CHECK_EQ(H.Transport->Sent.Num(), 3); // me, refresh, me
	CHECK(H.Transport->Header(0, TEXT("Authorization")) != H.Transport->Header(2, TEXT("Authorization")));
}

TEST(Pipeline, SecondUnauthorizedIsNotRefreshedAgain)
{
	FHarness H;
	H.SignIn();
	H.Transport->Route(TEXT("auth/refresh"), FFakeReply::Json(200, RefreshReply()));
	H.Transport->Enqueue(FFakeReply::Json(401, TEXT("{\"error\":\"no\"}")));
	H.Transport->Enqueue(FFakeReply::Json(401, TEXT("{\"error\":\"still no\"}")));
	const auto Result = H.Get(TEXT("me"));
	CHECK(Result.IsError());
	CHECK(Result.GetError().IsUnauthorized());
	CHECK_EQ(Result.GetError().Message, TEXT("still no"));
	CHECK_EQ(H.RefreshCalls, 1);
}

TEST(Pipeline, RefusedRefreshEndsSessionOnceAndKeepsServerMessage)
{
	FHarness H;
	H.SignIn();
	int32 Expired = 0;
	H.Sessions->OnSessionExpired.AddLambda([&]() { ++Expired; });
	H.Transport->Route(TEXT("auth/refresh"), FFakeReply::Json(401, TEXT("{\"error\":\"Refresh token revoked\"}")));
	H.Transport->Enqueue(FFakeReply::Json(401, TEXT("{\"error\":\"Token expired\"}")));
	const auto Result = H.Get(TEXT("me"));
	CHECK(Result.IsError());
	CHECK_EQ(Result.GetError().Message, TEXT("Token expired"));
	CHECK(!H.Sessions->IsSignedIn());
	CHECK_EQ(Expired, 1);
	FStarhermitStoredSession Stored;
	CHECK(!H.Store->Load(Stored));
}

TEST(Pipeline, TransportFailureDuringRefreshKeepsSession)
{
	FHarness H(1);
	H.SignIn();
	H.Transport->Route(TEXT("auth/refresh"), FFakeReply::Failure());
	H.Transport->Enqueue(FFakeReply::Json(401, TEXT("{}")));
	const auto Result = H.Get(TEXT("me"));
	CHECK(Result.IsError());
	CHECK(H.Sessions->IsSignedIn());
}

TEST(Pipeline, ConcurrentUnauthorizedRequestsShareOneRefresh)
{
	FHarness H;
	H.SignIn();
	H.Transport->bDeferred = true;
	H.Transport->Route(TEXT("auth/refresh"), FFakeReply::Json(200, RefreshReply()));
	for (int I = 0; I < 3; ++I) H.Transport->Enqueue(FFakeReply::Json(401, TEXT("{}")));
	for (int I = 0; I < 3; ++I) H.Transport->Enqueue(FFakeReply::Json(200, TEXT("{}")));
	int32 Ok = 0;
	for (int I = 0; I < 3; ++I)
	{
		FStarhermitRequest Request = FStarhermitRequest::Make(TEXT("test.get"), TEXT("GET"), TEXT("me"));
		H.Rest->Send(MoveTemp(Request), [&Ok](const TStarhermitResult<FStarhermitApiResponse>& R) { if (R.IsOk()) ++Ok; });
	}
	for (int Round = 0; Round < 5; ++Round) H.Transport->Flush();
	CHECK_EQ(Ok, 3);
	CHECK_EQ(H.RefreshCalls, 1);
}

TEST(Pipeline, RetriesTransientFailuresOfIdempotentRequests)
{
	FHarness H;
	H.SignIn();
	H.Transport->Enqueue(FFakeReply::Json(503, TEXT("{}")));
	H.Transport->Enqueue(FFakeReply::Failure());
	H.Transport->Enqueue(FFakeReply::Json(200, TEXT("{}")));
	CHECK(H.Get(TEXT("me")).IsOk());
	CHECK_EQ(H.Transport->Sent.Num(), 3);
	CHECK_EQ(H.Rest->GetDiagnostics().RetriesSpent, 2);
}

TEST(Pipeline, NeverRetriesNonIdempotentPost)
{
	FHarness H;
	H.SignIn();
	H.Transport->Enqueue(FFakeReply::Json(503, TEXT("{\"error\":\"busy\"}")));
	TOptional<TStarhermitResult<FStarhermitApiResponse>> Out;
	H.Rest->Send(FStarhermitRequest::Make(TEXT("x.post"), TEXT("POST"), TEXT("things")), [&](const TStarhermitResult<FStarhermitApiResponse>& R) { Out = R; });
	H.Scheduler->RunAll();
	REQUIRE(Out.IsSet());
	CHECK(Out->IsError());
	CHECK_EQ(Out->GetError().Status, 503);
	CHECK_EQ(H.Transport->Sent.Num(), 1);
}

TEST(Pipeline, RetryAfterIsHonoured)
{
	FHarness H;
	H.SignIn();
	H.Transport->Enqueue(FFakeReply::Json(429, TEXT("{}")).Header(TEXT("Retry-After"), TEXT("3")));
	H.Transport->Enqueue(FFakeReply::Json(200, TEXT("{}")));
	TOptional<TStarhermitResult<FStarhermitApiResponse>> Out;
	H.Rest->Send(FStarhermitRequest::Make(TEXT("x.get"), TEXT("GET"), TEXT("me")), [&](const TStarhermitResult<FStarhermitApiResponse>& R) { Out = R; });
	CHECK(!Out.IsSet());
	CHECK(H.Scheduler->LastDelay == 3.0);
	H.Scheduler->Advance(2.9);
	CHECK(!Out.IsSet());
	H.Scheduler->Advance(0.2);
	CHECK(Out.IsSet() && Out->IsOk());
}

TEST(Pipeline, ErrorBodiesAreTypedAndRedacted)
{
	FHarness H;
	H.SignIn();
	H.Transport->Enqueue(FFakeReply::Json(413, TEXT("{\"error\":\"Too big\",\"code\":\"cloud_save_too_large\",\"limit\":1048576,\"used\":2,\"limitKey\":\"cloud_saves.max_bytes\",\"token\":\"secret-token\"}")));
	const auto Result = H.Get(TEXT("me/cloud-saves/x"));
	REQUIRE(Result.IsError());
	const FStarhermitError& Error = Result.GetError();
	CHECK(Error.IsQuotaExceeded());
	CHECK_EQ(Error.ErrorCode, TEXT("cloud_save_too_large"));
	CHECK(Error.Limit.IsSet() && Error.Limit.GetValue() == 1048576);
	CHECK_EQ(Error.LimitKey, TEXT("cloud_saves.max_bytes"));
	CHECK(!Error.Body.Contains(TEXT("secret-token"), ESearchCase::CaseSensitive));
	CHECK(!H.Logger->Contains(TEXT("secret-token")));
	CHECK_EQ(Error.OperationId, TEXT("test.get"));
}

TEST(Pipeline, PurchaseRequiredCarriesThePrice)
{
	const TArray<uint8> Body = FStarhermitText::ToUtf8(TEXT("{\"error\":\"This game costs 500 PLK; buy access to play it.\",\"code\":\"purchase_required\",\"price\":500}"));
	const FStarhermitError Error = FStarhermitRestClient::MakeApiError(402, {}, Body, TEXT("POST"), TEXT("u"), TEXT("x.y"), FDateTime(), 1000);
	CHECK_EQ(Error.ErrorCode, TEXT("purchase_required"));
	CHECK(Error.Price.IsSet() && Error.Price.GetValue() == 500);
}

TEST(Pipeline, OauthCodeIsNeverReadAsErrorCode)
{
	const TArray<uint8> Body = FStarhermitText::ToUtf8(TEXT("{\"error\":\"The code was rejected.\",\"code\":\"4/0AY0e-g7abc\"}"));
	const FStarhermitError Error = FStarhermitRestClient::MakeApiError(400, {}, Body, TEXT("GET"), TEXT("u"), TEXT("x.y"), FDateTime(), 1000);
	CHECK(Error.ErrorCode.IsEmpty());
	CHECK(!Error.Body.Contains(TEXT("4/0AY0e"), ESearchCase::CaseSensitive));
}

TEST(Pipeline, ValidationErrorsByField)
{
	const TArray<uint8> Body = FStarhermitText::ToUtf8(TEXT("{\"title\":\"One or more validation errors occurred.\",\"errors\":{\"name\":[\"Required\",\"Too short\"]},\"traceId\":\"t-1\"}"));
	const FStarhermitError Error = FStarhermitRestClient::MakeApiError(400, {}, Body, TEXT("POST"), TEXT("u"), TEXT("x.y"), FDateTime(), 1000);
	CHECK_EQ(Error.Message, TEXT("One or more validation errors occurred."));
	CHECK_EQ(Error.RequestId, TEXT("t-1"));
	REQUIRE(Error.ValidationErrors.Contains(TEXT("name")));
	CHECK_EQ(Error.ValidationErrors.Find(TEXT("name"))->Num(), 2);
}

TEST(Pipeline, NotModifiedOnlyForConditionalRequests)
{
	FHarness H;
	H.SignIn();
	H.Transport->Enqueue(FFakeReply::Empty(304));
	CHECK(H.Get(TEXT("x")).IsError());

	H.Transport->Enqueue(FFakeReply::Empty(304));
	TOptional<TStarhermitResult<FStarhermitApiResponse>> Out;
	FStarhermitRequest Request = FStarhermitRequest::Make(TEXT("x.get"), TEXT("GET"), TEXT("x"));
	Request.bAcceptsNotModified = true;
	H.Rest->Send(MoveTemp(Request), [&](const TStarhermitResult<FStarhermitApiResponse>& R) { Out = R; });
	CHECK(Out.IsSet() && Out->IsOk() && Out->GetValue().Status == 304);
}

TEST(Pipeline, CancelCallsBackOnceWithCancelled)
{
	FHarness H;
	H.SignIn();
	H.Transport->bDeferred = true;
	H.Transport->Enqueue(FFakeReply::Json(200, TEXT("{}")));
	int32 Calls = 0;
	bool bCancelled = false;
	FStarhermitRequestHandle Handle = H.Rest->Send(FStarhermitRequest::Make(TEXT("x.get"), TEXT("GET"), TEXT("me")),
		[&](const TStarhermitResult<FStarhermitApiResponse>& R) { ++Calls; bCancelled = R.IsError() && R.GetError().IsCancelled(); });
	CHECK(Handle.IsActive());
	Handle.Cancel();
	H.Transport->Flush();
	CHECK_EQ(Calls, 1);
	CHECK(bCancelled);
	CHECK(!Handle.IsActive());
	CHECK_EQ(H.Rest->GetDiagnostics().InFlight, 0);
}

TEST(Pipeline, LaunchCredentialNeedsATokenForTheSlug)
{
	FHarness H;
	H.SignIn();
	FStarhermitRequest Request = FStarhermitRequest::Make(TEXT("games.x"), TEXT("GET"), TEXT("games/chess"));
	Request.WithCredential(EStarhermitCredential::Launch).WithGameSlug(TEXT("chess"));
	TOptional<TStarhermitResult<FStarhermitApiResponse>> Out;
	H.Rest->Send(Request, [&](const TStarhermitResult<FStarhermitApiResponse>& R) { Out = R; });
	REQUIRE(Out.IsSet());
	CHECK(Out->GetError().Kind == EStarhermitErrorKind::FeatureUnavailable);

	FStarhermitScopedToken Launch;
	Launch.Token = TEXT("launch-abc");
	H.Credentials->SetLaunchToken(TEXT("Chess"), Launch);
	H.Transport->Enqueue(FFakeReply::Json(200, TEXT("{}")));
	Out.Reset();
	H.Rest->Send(Request, [&](const TStarhermitResult<FStarhermitApiResponse>& R) { Out = R; });
	CHECK(Out.IsSet() && Out->IsOk());
	CHECK_EQ(H.Transport->Header(0, TEXT("Authorization")), TEXT("Bearer launch-abc"));
}

TEST(Pipeline, LaunchTokenRefusalIsNotRefreshedWithTheAccountSession)
{
	FHarness H;
	H.SignIn();
	FStarhermitScopedToken Launch;
	Launch.Token = TEXT("launch-abc");
	H.Credentials->SetLaunchToken(TEXT("chess"), Launch);
	H.Transport->Enqueue(FFakeReply::Json(401, TEXT("{}")));
	FStarhermitRequest Request = FStarhermitRequest::Make(TEXT("games.x"), TEXT("GET"), TEXT("games/chess"));
	Request.WithCredential(EStarhermitCredential::Launch).WithGameSlug(TEXT("chess"));
	TOptional<TStarhermitResult<FStarhermitApiResponse>> Out;
	H.Rest->Send(Request, [&](const TStarhermitResult<FStarhermitApiResponse>& R) { Out = R; });
	CHECK(Out.IsSet() && Out->GetError().IsUnauthorized());
	CHECK_EQ(H.RefreshCalls, 0);
}

TEST(Pipeline, LogsAreRedacted)
{
	FHarness H;
	H.SignIn();
	H.Transport->Enqueue(FFakeReply::Json(404, TEXT("{\"error\":\"nope\"}")));
	FStarhermitRequest Request = FStarhermitRequest::Make(TEXT("x.get"), TEXT("GET"), TEXT("thing"));
	Request.AddQuery(TEXT("token"), TEXT("hunter2"));
	H.Rest->Send(MoveTemp(Request), [](const TStarhermitResult<FStarhermitApiResponse>&) {});
	CHECK(H.Logger->Lines.Num() > 0);
	CHECK(!H.Logger->Contains(TEXT("hunter2")));
	CHECK(H.Logger->Contains(TEXT("token=***")));
}

TEST(Session, ClaimsAreReadWithoutVerification)
{
	const FStarhermitSession Session(Jwt(Future), TEXT("r"));
	CHECK_EQ(Session.GetUserId(), TEXT("11111111-1111-1111-1111-111111111111"));
	CHECK_EQ(Session.GetAuthenticationMethod(), TEXT("public_key"));
	CHECK_EQ(Session.GetPermissions().Num(), 2);
	CHECK(Session.GetExpiresAt().IsSet());
	CHECK(!Session.ToString().Contains(TEXT("r)"), ESearchCase::CaseSensitive));
	CHECK(!Session.ToString().Contains(Session.GetAccessToken(), ESearchCase::CaseSensitive));
	CHECK(FStarhermitSession(TEXT("not-a-jwt"), TEXT("r")).GetUserId().IsEmpty());
}

namespace
{
	struct FProbeModel
	{
		FString Name;
	};
	void StarhermitReadJson(const FStarhermitJsonValue& Json, FProbeModel& Out) { Out.Name = Json[TEXT("name")].AsString(); }

	class FProbeService : public FStarhermitServiceBase
	{
	public:
		using FStarhermitServiceBase::FStarhermitServiceBase;
		void Read(TStarhermitCallback<FProbeModel> Cb, const TCHAR* Unwrap = nullptr) const
		{
			SendModel<FProbeModel>(FStarhermitRequest::Make(TEXT("probe.read"), TEXT("GET"), TEXT("probe")), MoveTemp(Cb), Unwrap);
		}
		void Download(TStarhermitCallback<FStarhermitBinary> Cb) const
		{
			SendBinary(FStarhermitRequest::Make(TEXT("probe.download"), TEXT("GET"), TEXT("probe")), MoveTemp(Cb));
		}
	};
}

TEST(Service, ModelShapeIsChecked)
{
	FHarness H;
	H.SignIn();
	FProbeService Service(H.Rest.ToSharedRef());
	H.Transport->Enqueue(FFakeReply::Json(200, TEXT("[1]")));
	bool bSerialization = false;
	Service.Read([&](const TStarhermitResult<FProbeModel>& R) { bSerialization = R.IsError() && R.GetError().Kind == EStarhermitErrorKind::Serialization; });
	CHECK(bSerialization);

	H.Transport->Enqueue(FFakeReply::Json(200, TEXT("not json")));
	bSerialization = false;
	Service.Read([&](const TStarhermitResult<FProbeModel>& R) { bSerialization = R.IsError() && R.GetError().Kind == EStarhermitErrorKind::Serialization; });
	CHECK(bSerialization);

	H.Transport->Enqueue(FFakeReply::Json(200, TEXT("{\"wrapped\":{\"name\":\"n\"}}")));
	FString Name;
	Service.Read([&](const TStarhermitResult<FProbeModel>& R) { if (R.IsOk()) Name = R.GetValue().Name; }, TEXT("wrapped"));
	CHECK_EQ(Name, TEXT("n"));
}

TEST(Service, BinaryCarriesTypeNameAndVersion)
{
	FHarness H;
	H.SignIn();
	FProbeService Service(H.Rest.ToSharedRef());
	H.Transport->Enqueue(FFakeReply::Json(200, TEXT("abc")).Header(TEXT("ETag"), TEXT("\"v1\"")).Header(TEXT("Content-Disposition"), TEXT("attachment; filename=\"save.bin\"")));
	FStarhermitBinary Got;
	Service.Download([&](const TStarhermitResult<FStarhermitBinary>& R) { if (R.IsOk()) Got = R.GetValue(); });
	CHECK_EQ(Got.Data.Num(), 3);
	CHECK_EQ(Got.ETag, TEXT("\"v1\""));
	CHECK_EQ(Got.FileName, TEXT("save.bin"));
}

TEST(Options, WebSocketBaseIsDerived)
{
	FStarhermitOptions Options;
	CHECK_EQ(Options.ResolveWebSocketBaseUrl(), TEXT("wss://api.starhermit.com/ws/v1/"));
	CHECK(Options.Validate().IsEmpty());
	Options.ApiBaseUrl = TEXT("http://localhost:5000/api/v1/");
	CHECK_EQ(Options.ResolveWebSocketBaseUrl(), TEXT("ws://localhost:5000/ws/v1/"));
	CHECK(!Options.Validate().IsEmpty());
	Options.bAllowInsecureTransport = true;
	CHECK(Options.Validate().IsEmpty());
}
