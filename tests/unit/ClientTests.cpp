#include "TestFramework.h"
#include "Fakes.h"

#include "StarhermitClient.h"
#include "Sockets/StarhermitVoiceConnection.h"

#include <cmath>

namespace
{
	FString Jwt(const TCHAR* Sub, int64 Exp = 4102444800)
	{
		return MakeJwt(FString(TEXT("{\"sub\":\"")) + Sub + TEXT("\",\"exp\":") + FStarhermitText::FromInt64(Exp) + TEXT(",\"auth_method\":\"public_key\"}"));
	}

	class FFakeSigner : public IStarhermitSigner
	{
	public:
		TArray<uint8> Signed;
		bool bFail = false;
		virtual FString GetKeyType() const override { return TEXT("Ed25519"); }
		virtual FString GetPublicKeyData() const override { return TEXT("PUBKEY"); }
		virtual void Sign(const TArray<uint8>& Payload, TFunction<void(bool, const TArray<uint8>&)> OnSigned) override
		{
			Signed = Payload;
			OnSigned(!bFail, TArray<uint8>{1, 2, 3});
		}
	};

	struct FClientHarness
	{
		TSharedRef<FFakeTransport> Transport = MakeShared<FFakeTransport>();
		TSharedRef<FFakeScheduler> Scheduler = MakeShared<FFakeScheduler>();
		TSharedRef<FFakeSocketFactory> Sockets = MakeShared<FFakeSocketFactory>();
		TSharedRef<FStarhermitMemoryTokenStore> Store = MakeShared<FStarhermitMemoryTokenStore>();
		TSharedRef<FFakeSigner> Signer = MakeShared<FFakeSigner>();
		TSharedPtr<FStarhermitClient> Client;

		FClientHarness()
		{
			FStarhermitOptions Options;
			Options.ApiBaseUrl = TEXT("https://api.test/api/v1/");
			Options.Transport = Transport;
			Options.Scheduler = Scheduler;
			Options.WebSocketFactory = Sockets;
			Options.TokenStore = Store;
			Options.Signer = Signer;
			Options.GameSlug = TEXT("chess");
			FString Error;
			Client = FStarhermitClient::Create(Options, &Error);
			check(Client.IsValid());
		}
	};

	const TCHAR* ChallengeJson = TEXT("{\"challengeId\":\"c0ffee00-0000-0000-0000-000000000001\",\"expiresIn\":300,\"payload\":{"
		"\"challengeId\":\"c0ffee00-0000-0000-0000-000000000001\",\"fingerprint\":\"SHA256:ab<c>\",\"issuer\":\"starhermit\",\"audience\":\"starhermit-api\","
		"\"expiry\":\"2026-10-26T12:05:00+00:00\",\"nonce\":\"q+Zx/9a=\",\"clientTimestamp\":\"2026-10-26T12:00:00.1234567+00:00\"}}");
}

TEST(Client, CreateValidatesOptions)
{
	FStarhermitOptions Options;
	FString Error;
	CHECK(!FStarhermitClient::Create(Options, &Error).IsValid());
	CHECK(Error.Contains(TEXT("transport")));
	Options.Transport = MakeShared<FFakeTransport>();
	Options.Scheduler = MakeShared<FFakeScheduler>();
	Options.ApiBaseUrl = TEXT("http://localhost/api/v1/");
	CHECK(!FStarhermitClient::Create(Options, &Error).IsValid());
	Options.bAllowInsecureTransport = true;
	CHECK(FStarhermitClient::Create(Options, &Error).IsValid());
}

TEST(Auth, CanonicalChallengePayloadMirrorsTheServersSerialisation)
{
	FStarhermitJsonValue Json;
	REQUIRE(FStarhermitJsonValue::Parse(ChallengeJson, Json));
	FStarhermitPublicKeyChallenge Challenge;
	StarhermitReadJson(Json, Challenge);
	const FString Canonical = FStarhermitText::FromUtf8(FStarhermitAuthApi::CanonicalChallengePayload(Challenge.Payload));
	CHECK_EQ(Canonical, TEXT("{\"ChallengeId\":\"c0ffee00-0000-0000-0000-000000000001\",\"Fingerprint\":\"SHA256:ab\\u003Cc\\u003E\",\"Issuer\":\"starhermit\",\"Audience\":\"starhermit-api\","
		"\"Expiry\":\"2026-10-26T12:05:00+00:00\",\"Nonce\":\"q\\u002BZx/9a=\",\"ClientTimestamp\":\"2026-10-26T12:00:00.1234567+00:00\"}"));
}

TEST(Auth, SignInWithPublicKeyRunsTheWholeFlowAndStoresTheSession)
{
	FClientHarness H;
	H.Transport->Route(TEXT("public-key/challenge"), FFakeReply::Json(200, ChallengeJson));
	H.Transport->Route(TEXT("public-key/complete"), FFakeReply::Json(200, FString(TEXT("{\"userId\":\"u-1\",\"accessToken\":\"")) + Jwt(TEXT("u-1")) + TEXT("\",\"refreshToken\":\"r-1\"}")));
	FStarhermitSessionInfo Info;
	H.Client->Auth().SignInWithPublicKey([&](const TStarhermitResult<FStarhermitSessionInfo>& R) { if (R.IsOk()) Info = R.GetValue(); });
	CHECK_EQ(Info.UserId, TEXT("u-1"));
	CHECK_EQ(Info.AuthenticationMethod, TEXT("public_key"));
	CHECK(H.Client->IsSignedIn());
	CHECK(FStarhermitText::FromUtf8(H.Signer->Signed).StartsWith(TEXT("{\"ChallengeId\"")));
	FStarhermitJsonValue Complete;
	REQUIRE(FStarhermitJsonValue::ParseUtf8(H.Transport->Sent[1].Body, Complete));
	CHECK_EQ(Complete[TEXT("signature")].AsString(), TEXT("AQID"));
	CHECK_EQ(Complete[TEXT("keyType")].AsString(), TEXT("Ed25519"));
	FStarhermitStoredSession Stored;
	CHECK(H.Store->Load(Stored));
	CHECK_EQ(Stored.RefreshToken, TEXT("r-1"));
}

TEST(Auth, SignOutAlwaysEndsTheLocalSession)
{
	FClientHarness H;
	H.Client->Auth().AdoptSession(Jwt(TEXT("u")), TEXT("r"));
	H.Transport->Route(TEXT("auth/logout"), FFakeReply::Failure());
	bool bDone = false;
	H.Client->Auth().SignOut([&](const TStarhermitResult<FStarhermitNoContent>& R) { bDone = R.IsOk(); });
	CHECK(bDone);
	CHECK(!H.Client->IsSignedIn());
	CHECK(H.Transport->BodyText(0).Contains(TEXT("\"refreshToken\":\"r\""), ESearchCase::CaseSensitive));
}

TEST(Auth, OAuthRedirectFragmentIsAdopted)
{
	FClientHarness H;
	const FString Url = FString(TEXT("myGame://signed-in#access_token=")) + Jwt(TEXT("u-9")) + TEXT("&refresh_token=r%2B9&token_type=Bearer&expires_in=900");
	const auto Result = H.Client->Auth().CompleteOAuthRedirect(Url);
	REQUIRE(Result.IsOk());
	CHECK_EQ(Result.GetValue().UserId, TEXT("u-9"));
	CHECK_EQ(H.Client->GetSessions().GetCurrent()->GetRefreshToken(), TEXT("r+9"));
	CHECK(H.Client->Auth().CompleteOAuthRedirect(TEXT("x://y#error=access_denied")).IsError());
	CHECK_EQ(H.Client->Auth().BuildAuthorizeUrl(TEXT("google"), TEXT("desktop")), TEXT("https://api.test/api/v1/auth/oauth/google/authorize?client=desktop"));
}

TEST(Auth, RefreshGoesThroughTheTypedRefreshOperation)
{
	FClientHarness H;
	H.Client->Auth().AdoptSession(Jwt(TEXT("u"), 1600000000), TEXT("old"));
	H.Transport->Route(TEXT("auth/refresh"), FFakeReply::Json(200, FString(TEXT("{\"accessToken\":\"")) + Jwt(TEXT("u")) + TEXT("\",\"refreshToken\":\"new\"}")));
	H.Transport->Enqueue(FFakeReply::Json(200, TEXT("[]")));
	bool bOk = false;
	H.Client->Friends().GetFriends([&](const auto& R) { bOk = R.IsOk(); });
	CHECK(bOk);
	CHECK_EQ(H.Client->GetSessions().GetCurrent()->GetRefreshToken(), TEXT("new"));
	CHECK(H.Transport->Sent[0].Url.EndsWith(TEXT("auth/refresh")));
	CHECK(H.Transport->Header(0, TEXT("Authorization")).IsEmpty());
}

TEST(Game, MintedLaunchTokenIsStoredAndUsedByLaunchScopedClients)
{
	FClientHarness H;
	H.Client->Auth().AdoptSession(Jwt(TEXT("u")), TEXT("r"));
	H.Transport->Route(TEXT("launch-token"), FFakeReply::Json(200, TEXT("{\"token\":\"launch-1\",\"expiresInSeconds\":3600}")));
	CHECK(!H.Client->Game(TEXT("chess")).HasLaunchToken());
	H.Client->Game(TEXT("chess")).MintLaunchToken();
	CHECK(H.Client->Game(TEXT("chess")).HasLaunchToken());

	const FStarhermitGameApi Launch = H.Client->Game(TEXT("chess")).WithLaunchToken();
	CHECK(Launch.IsLaunchScoped());
	H.Transport->Enqueue(FFakeReply::Json(200, TEXT("{}")));
	Launch.GetInfo([](const auto&) {});
	CHECK_EQ(H.Transport->Header(1, TEXT("Authorization")), TEXT("Bearer launch-1"));

	// An unscoped client takes the launch token for a named game.
	H.Transport->Enqueue(FFakeReply::Json(200, TEXT("[]")));
	H.Client->RealtimeRooms().WithLaunchToken(TEXT("chess")).GetJoinedRooms([](const auto&) {});
	CHECK_EQ(H.Transport->Header(2, TEXT("Authorization")), TEXT("Bearer launch-1"));

	// Expiry is honoured.
	H.Scheduler->Advance(3601);
	CHECK(!H.Client->Game(TEXT("chess")).HasLaunchToken());
}

TEST(GameServer, SignInSendsTheKeyAsAHeaderAndStoresTheServerToken)
{
	FClientHarness H;
	H.Transport->Route(TEXT("server/token"), FFakeReply::Json(200, TEXT("{\"token\":\"srv-1\",\"expiresInSeconds\":600}")));
	H.Client->GameServer(TEXT("chess")).SignIn(TEXT("deploy-key"));
	CHECK(H.Client->GameServer(TEXT("chess")).HasServerToken());
	CHECK_EQ(H.Transport->Header(0, TEXT("X-Starhermit-Refresh-Key")), TEXT("deploy-key"));
	CHECK(H.Transport->Header(0, TEXT("Authorization")).IsEmpty());
	H.Transport->Enqueue(FFakeReply::Json(200, TEXT("{}")));
	H.Client->GameServer(TEXT("chess")).GetSession(TEXT("s1"), [](const auto&) {});
	CHECK_EQ(H.Transport->Header(1, TEXT("Authorization")), TEXT("Bearer srv-1"));
}

TEST(Client, ClockSynchronisationCreditsHalfTheRoundTrip)
{
	FClientHarness H;
	H.Transport->bDeferred = true;
	const int64 LocalMs = FStarhermitText::ToUnixMilliseconds(H.Scheduler->UtcNow());
	H.Transport->Enqueue(FFakeReply::Json(200, FString(TEXT("{\"serverTime\":")) + FStarhermitText::FromInt64(LocalMs + 5100) + TEXT(",\"serverTimeIso\":\"2026-10-26T12:00:05Z\"}")));
	bool bOk = false;
	H.Client->SynchronizeClock([&](const auto& R) { bOk = R.IsOk(); });
	H.Scheduler->Now += 0.2;
	H.Transport->Flush();
	REQUIRE(bOk);
	CHECK(std::fabs(H.Client->GetServerClock().OffsetSeconds - 5.0) < 1e-6);
	CHECK(std::fabs(H.Client->GetServerClock().RoundTripSeconds - 0.2) < 1e-9);
	CHECK(H.Transport->Sent[0].Url.Contains(TEXT("clientTime=")));
}

TEST(Client, ShutdownCancelsRequestsAndClosesConnections)
{
	FClientHarness H;
	H.Client->Auth().AdoptSession(Jwt(TEXT("u")), TEXT("r"));
	H.Transport->bDeferred = true;
	bool bCancelled = false;
	H.Client->Me().GetProfile([&](const auto& R) { bCancelled = R.IsError() && R.GetError().IsCancelled(); });
	TSharedRef<FStarhermitVoiceConnection> Voice = H.Client->CreateVoiceConnection(TEXT("room"));
	CHECK_EQ(H.Client->GetDiagnostics().Connections.Num(), 1);
	H.Client->Shutdown();
	CHECK(bCancelled);
	CHECK(Voice->GetState() == EStarhermitConnectionState::Disconnected);
	CHECK(H.Client->GetDiagnostics().bSignedIn);
}

#include "Sockets/StarhermitGameConnection.h"
#include "Sockets/StarhermitRealtimeConnection.h"

TEST(Client, ConnectionFactoriesUseTheConfiguredGame)
{
	FClientHarness H;
	H.Client->Auth().AdoptSession(Jwt(TEXT("u")), TEXT("r"));
	H.Transport->Route(TEXT("connection-tickets"), FFakeReply::Json(200, TEXT("{\"ticket\":\"t\",\"expiresIn\":30}")));
	TSharedRef<FStarhermitGameConnection> Game = H.Client->CreateGameConnection(TEXT("s-1"));
	Game->Connect();
	CHECK(H.Sockets->Last().Url.StartsWith(TEXT("wss://api.test/ws/v1/games?sessionId=s-1")));
	TSharedRef<FStarhermitRealtimeConnection> Room = H.Client->CreateRealtimeConnection(TEXT("r-1"));
	Room->Connect();
	CHECK(H.Sockets->Last().Url.Contains(TEXT("roomId=r-1")));
	CHECK_EQ(H.Client->GetDiagnostics().Connections.Num(), 2);
}

TEST(Client, PublicGameReadsWorkSignedOutAndKeepTheLaunchToken)
{
	FClientHarness H;
	H.Transport->Enqueue(FFakeReply::Json(200, TEXT("[]")));
	bool bOk = false;
	H.Client->Game(TEXT("chess")).GetLeaderboards([&](const auto& Result) { bOk = Result.IsOk(); });
	CHECK(bOk);
	REQUIRE(H.Transport->Sent.Num() == 1);
	CHECK(H.Transport->Header(0, TEXT("Authorization")).IsEmpty());

	FStarhermitScopedToken Launch;
	Launch.Token = TEXT("launch-xyz");
	H.Client->GetCredentials().SetLaunchToken(TEXT("chess"), Launch);
	H.Transport->Enqueue(FFakeReply::Json(200, TEXT("[]")));
	H.Client->Game(TEXT("chess")).WithLaunchToken().GetLeaderboards([](const auto&) {});
	REQUIRE(H.Transport->Sent.Num() == 2);
	CHECK_EQ(H.Transport->Header(1, TEXT("Authorization")), TEXT("Bearer launch-xyz"));
}
